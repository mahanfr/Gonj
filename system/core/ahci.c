#include "../gonj_ipc.h"
#include "../lib/proto/block.h"
#include <stdint.h>

// AHCI driver, one SATA disk, polling. Handles: 0 PCI config space of this controller,
// 1 its register BAR, 2 DMA memory, 3 receive side of the block endpoint. arg = BAR size.
#define H_CFG 0
#define H_BAR 1
#define H_DMA 2
#define H_EP  3

typedef struct {
    volatile uint32_t clb, clbu, fb, fbu, is, ie, cmd, rsv0, tfd, sig, ssts, sctl, serr, sact, ci, sntf, fbs;
    volatile uint32_t rsv1[11];
    volatile uint32_t vendor[4];
} HBAPort;

typedef struct {
    volatile uint32_t cap, ghc, is, pi, vs, cccCtl, cccPorts, emLoc, emCtl, cap2, bohc;
    volatile uint8_t  rsv[0xA0 - 0x2C];
    volatile uint8_t  vendor[0x100 - 0xA0];
    HBAPort ports[];
} HBAMem;

typedef struct {
    uint8_t  flags0, flags1;            // flags0: command FIS length in dwords (5) | write << 6
    uint16_t prdtl;
    volatile uint32_t prdbc;
    uint32_t ctba, ctbau;
    uint32_t rsv[4];
} CmdHdr;

typedef struct {
    uint8_t cfis[64];
    uint8_t acmd[16];
    uint8_t rsv[48];
    struct { uint32_t dba, dbau, rsv, dbc; } prdt[1];
} CmdTable;

_Static_assert(sizeof(HBAPort) == 0x80, "port registers");
_Static_assert(__builtin_offsetof(HBAMem, ports) == 0x100, "ports start at 0x100");
_Static_assert(sizeof(CmdHdr) == 32, "command header");

#define PXCMD_ST   0x0001u
#define PXCMD_FRE  0x0010u
#define PXCMD_FR   0x4000u
#define PXCMD_CR   0x8000u
#define PXIS_FATAL ((1u << 30) | (1u << 29) | (1u << 28) | (1u << 27))
#define TFD_BUSY   0x80u
#define TFD_DRQ    0x08u
#define TFD_ERR    0x01u
#define TFD_DF     0x20u
#define SIG_ATA    0x00000101u

#define ATA_READ_DMA_EXT 0x25
#define ATA_IDENTIFY     0xEC

// One contiguous DMA block: command list, received FIS, one command table, a bounce buffer.
#define OFF_CLB    0x000
#define OFF_FIS    0x400
#define OFF_TABLE  0x800
#define OFF_BOUNCE 0x1000
#define BOUNCE_BYTES (64 * 1024)
#define BOUNCE_SECTORS (BOUNCE_BYTES / 512)
#define DMA_BYTES (OFF_BOUNCE + BOUNCE_BYTES)

static HBAPort*  g_port;
static CmdHdr*   g_hdr;
static CmdTable* g_table;
static uint8_t*  g_bounce;
static uint64_t  g_bouncePhys;
static uint64_t  g_sectors;

static void barrier(void) { asm volatile("" ::: "memory"); }

static int wait_clear(volatile uint32_t* reg, uint32_t mask, uint64_t ms) {
    uint64_t end = gonj_uptime() + ms;
    while (*reg & mask) {
        if (gonj_uptime() > end) return 0;
        gonj_yield();
    }
    return 1;
}

static int port_stop(HBAPort* p) {
    p->cmd &= ~PXCMD_ST;
    if (!wait_clear(&p->cmd, PXCMD_CR, 500)) return 0;
    p->cmd &= ~PXCMD_FRE;
    return wait_clear(&p->cmd, PXCMD_FR, 500);
}

static int port_start(HBAPort* p) {
    if (!wait_clear(&p->cmd, PXCMD_CR, 500)) return 0;
    p->cmd |= PXCMD_FRE;
    p->cmd |= PXCMD_ST;
    return 1;
}

static void recover(void) {
    g_port->serr = 0xFFFFFFFFu;
    g_port->is = 0xFFFFFFFFu;
    if (port_stop(g_port)) (void) port_start(g_port);
}

// One DMA command through slot 0. bytes is the transfer size, count the sector count field.
static int issue(uint8_t cmd, uint64_t lba, uint32_t count, uint32_t bytes) {
    HBAPort* p = g_port;
    p->is = 0xFFFFFFFFu;

    memset(g_table, 0, sizeof(CmdTable));
    g_hdr->flags0 = 5;                  // 5 dwords of command FIS, read from device
    g_hdr->flags1 = 0;
    g_hdr->prdtl = 1;
    g_hdr->prdbc = 0;
    g_table->prdt[0].dba  = (uint32_t) g_bouncePhys;
    g_table->prdt[0].dbau = (uint32_t)(g_bouncePhys >> 32);
    g_table->prdt[0].dbc  = bytes - 1;

    uint8_t* f = g_table->cfis;
    f[0] = 0x27;                        // register host-to-device
    f[1] = 0x80;                        // this is a command
    f[2] = cmd;
    f[4] = (uint8_t) lba;         f[5] = (uint8_t)(lba >> 8);   f[6] = (uint8_t)(lba >> 16);
    f[7] = 1 << 6;                      // LBA mode
    f[8] = (uint8_t)(lba >> 24);  f[9] = (uint8_t)(lba >> 32);  f[10] = (uint8_t)(lba >> 40);
    f[12] = (uint8_t) count;      f[13] = (uint8_t)(count >> 8);

    if (!wait_clear(&p->tfd, TFD_BUSY | TFD_DRQ, 1000)) { recover(); return -1; }
    barrier();
    p->ci = 1;

    uint64_t end = gonj_uptime() + 2000;
    while (p->ci & 1) {
        if ((p->is & PXIS_FATAL) || gonj_uptime() > end) { recover(); return -1; }
        gonj_yield();
    }
    if ((p->is & PXIS_FATAL) || (p->tfd & (TFD_ERR | TFD_DF))) { recover(); return -1; }
    return 0;
}

static int identify(void) {
    if (issue(ATA_IDENTIFY, 0, 0, 512) != 0) return -1;
    const uint16_t* w = (const uint16_t*) g_bounce;
    if (w[83] & (1u << 10))
        g_sectors = (uint64_t) w[100] | ((uint64_t) w[101] << 16) | ((uint64_t) w[102] << 32) | ((uint64_t) w[103] << 48);
    else
        g_sectors = (uint64_t) w[60] | ((uint64_t) w[61] << 16);
    return g_sectors ? 0 : -1;
}

static int init_controller(uint64_t barSize) {
    volatile uint16_t* cfg = gonj_mmio_map(H_CFG, 0, 4096);
    if (!cfg) { gonj_log("ahci: cannot map config space"); return -1; }
    cfg[2] |= (1u << 1) | (1u << 2);                    // command register: memory space + bus master

    HBAMem* hba = gonj_mmio_map(H_BAR, 0, barSize);
    if (!hba) { gonj_log("ahci: cannot map registers"); return -1; }
    hba->ghc |= 1u << 31;                               // AHCI enable

    uint32_t pi = hba->pi;
    for (uint32_t i = 0; i < 32; i++) {
        if (!(pi & (1u << i))) continue;
        if (0x100 + 0x80 * (uint64_t)(i + 1) > barSize) break;
        HBAPort* p = &hba->ports[i];
        if ((p->ssts & 0xF) != 3 || ((p->ssts >> 8) & 0xF) != 1) continue;
        if (p->sig != SIG_ATA) continue;
        g_port = p;
        break;
    }
    if (!g_port) { gonj_log("ahci: no SATA disk found"); return -1; }

    uint64_t phys;
    uint8_t* dma = gonj_dma_alloc(H_DMA, DMA_BYTES, &phys);
    if (!dma) { gonj_log("ahci: cannot allocate DMA memory"); return -1; }
    g_hdr = (CmdHdr*)(dma + OFF_CLB);
    g_table = (CmdTable*)(dma + OFF_TABLE);
    g_bounce = dma + OFF_BOUNCE;
    g_bouncePhys = phys + OFF_BOUNCE;

    if (!port_stop(g_port)) { gonj_log("ahci: port will not stop"); return -1; }
    uint64_t clb = phys + OFF_CLB, fis = phys + OFF_FIS, tbl = phys + OFF_TABLE;
    g_port->clb = (uint32_t) clb;  g_port->clbu = (uint32_t)(clb >> 32);
    g_port->fb  = (uint32_t) fis;  g_port->fbu  = (uint32_t)(fis >> 32);
    g_hdr->ctba = (uint32_t) tbl;  g_hdr->ctbau = (uint32_t)(tbl >> 32);
    g_port->serr = 0xFFFFFFFFu;
    g_port->is = 0xFFFFFFFFu;
    if (!port_start(g_port)) { gonj_log("ahci: port will not start"); return -1; }

    if (identify() != 0) { gonj_log("ahci: IDENTIFY failed"); return -1; }
    gonj_logf("ahci: disk with %llu sectors (%llu MiB)", (unsigned long long) g_sectors,
              (unsigned long long)(g_sectors / 2048));
    return 0;
}

static void reply(int handle, gonj_msg* r, int64_t status) {
    r->handle = HANDLE_NONE;
    r->data[0] = (uint64_t) status;
    gonj_reply(handle, r);
}

int gonj_main(uint64_t barSize) {
    if (init_controller(barSize) != 0) return 1;

    uint8_t* buf = NULL;
    uint64_t bufSize = 0;

    for (;;) {
        gonj_msg m;
        if (gonj_recv(H_EP, &m) < 0) return 1;
        if (m.label == MSG_NOTIFY || m.reply == HANDLE_NONE) {
            if (m.handle != HANDLE_NONE) gonj_close((int) m.handle);
            continue;
        }
        int rh = (int) m.reply;
        gonj_msg r = {0};
        r.label = m.label;

        switch (m.label) {
        case BLK_SETBUF: {
            int64_t st = BLK_E_ARG;
            if (m.handle != HANDLE_NONE) {
                void* mem = gonj_shm_map((int) m.handle);
                if (mem) {
                    if (buf) gonj_shm_unmap(buf);
                    buf = mem;
                    bufSize = m.data[0];
                    st = BLK_OK;
                }
                gonj_close((int) m.handle);
            }
            reply(rh, &r, st);
            break;
        }
        case BLK_INFO:
            r.data[1] = g_sectors;
            r.data[2] = 512;
            reply(rh, &r, BLK_OK);
            break;
        case BLK_READ: {
            uint64_t lba = m.data[0], count = m.data[1], off = m.data[2];
            if (!buf || count == 0 || off > bufSize || count * 512 > bufSize - off) { reply(rh, &r, BLK_E_ARG); break; }
            if (lba >= g_sectors || count > g_sectors - lba)                        { reply(rh, &r, BLK_E_RANGE); break; }
            int64_t st = BLK_OK;
            for (uint64_t done = 0; done < count && st == BLK_OK; ) {
                uint32_t n = count - done < BOUNCE_SECTORS ? (uint32_t)(count - done) : BOUNCE_SECTORS;
                if (issue(ATA_READ_DMA_EXT, lba + done, n, n * 512) != 0 &&
                    issue(ATA_READ_DMA_EXT, lba + done, n, n * 512) != 0) { st = BLK_E_IO; break; }   // one retry
                memcpy(buf + off + done * 512, g_bounce, (size_t) n * 512);
                done += n;
            }
            reply(rh, &r, st);
            break;
        }
        default:
            reply(rh, &r, BLK_E_ARG);
        }
    }
}
