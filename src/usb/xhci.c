#include "xhci.h"
#include <stdint.h>
#include "../apic/apic.h"
#include "../graphics/basic_graphics.h"
#include "../memory.h"
#include "../memory/heap.h"
#include "../memory/vmm.h"
#include "../paging/page_frame_allocator.h"
#include "../scheduling/pit.h"

// capability registers
#define CAP_CAPLENGTH   0x00
#define CAP_HCSPARAMS1  0x04
#define CAP_HCSPARAMS2  0x08
#define CAP_HCCPARAMS1  0x10
#define CAP_DBOFF       0x14
#define CAP_RTSOFF      0x18
// operational registers
#define OP_USBCMD       0x00
#define OP_USBSTS       0x04
#define OP_PAGESIZE     0x08
#define OP_CRCR         0x18
#define OP_DCBAAP       0x30
#define OP_CONFIG       0x38
#define OP_PORTSC(n)    (0x400 + 0x10 * (n))
// runtime registers (interrupter 0)
#define RT_IMAN         0x20
#define RT_ERSTSZ       0x28
#define RT_ERSTBA       0x30
#define RT_ERDP         0x38

#define CMD_RS          (1u << 0)
#define CMD_HCRST       (1u << 1)
#define STS_HCH         (1u << 0)
#define STS_CNR         (1u << 11)

#define PORTSC_CCS      (1u << 0)
#define PORTSC_PP       (1u << 9)
#define PORTSC_PED      (1u << 1)
#define PORTSC_PR       (1u << 4)
#define PORTSC_PRC      (1u << 21)
#define PORTSC_CHANGES  0x00FE0000u
#define PORTSC_KEEP     ((1u << 9) | (3u << 14) | (1u << 16) | (7u << 25))

#define EVT_CMD_DONE    33
#define EVT_PORT_STATUS 34
#define RING_TRBS       256

#define TRB_LINK                6
#define TRB_CMD_NOOP            23
#define TRB_CMD_ENABLE_SLOT     9
#define TRB_CMD_ADDRESS_DEVICE  11
#define TRB_TC                  (1u << 1)
#define TRB_TYPE(ctl)           (((ctl) >> 10) & 0x3F)


typedef struct {
    uint64_t param;
    uint32_t status;
    uint32_t control;
} XHCI_TRB;

typedef struct {
    uint64_t base;
    uint32_t size;
    uint32_t rsv;
} XHCI_ERSTEntry;

_Static_assert(sizeof(XHCI_TRB) == 16, "TRB must be 16 bytes");
_Static_assert(sizeof(XHCI_ERSTEntry) == 16, "ERST entry must be 16 bytes");

typedef struct {
    uint32_t slotId, port, speed;
    void* devCtx;
    void* inCtx;
    volatile XHCI_TRB* ep0Ring;
    uint32_t ep0Enq, ep0Cycle;
} XHCIDevice;

typedef struct {
    PCIDeviceHeader* pci;
    volatile uint8_t *cap, *op, *rt, *db;
    uint32_t maxSlots, maxPorts, ctxSize;
    bool s64;
    uint64_t* dcbaa;
    volatile XHCI_TRB* cmdRing;
    uint32_t cmdEnq, cmdCycle;
    volatile XHCI_TRB* evRing;
    uint32_t evDeq, evCycle;
    XHCIDevice* devs[256];
} XHCI;

static XHCI* g_xhci;

static inline uint32_t Rd32(volatile uint8_t* base, uint32_t off) {
    return *(volatile uint32_t*)(base + off);
}
static inline void Wr32(volatile uint8_t* base, uint32_t off, uint32_t v) {
    *(volatile uint32_t*)(base + off) = v;
}
static inline void Wr64(volatile uint8_t* base, uint32_t off, uint64_t v) {
    Wr32(base, off, (uint32_t) v);
    Wr32(base, off + 4, (uint32_t)(v >> 32));
}
static inline void Barrier(void) { asm volatile("" ::: "memory"); }

// The APIC timer is the only tick source after the PIC is disabled.
// Needs interrupts enabled.
static void DelayMs(uint64_t ms) {
    if (APIC_IsEnabled()) APIC_Sleep(ms);
    else                  PIT_Sleep(ms);
}

// Waits up to timeoutMs for (reg & mask) == want.
static bool WaitReg(volatile uint8_t* base, uint32_t off, uint32_t mask, uint32_t want, uint32_t timeoutMs) {
    for (uint32_t i = 0; i < timeoutMs; i++) {
        if ((Rd32(base, off) & mask) == want) return true;
        DelayMs(1);
    }
    return (Rd32(base, off) & mask) == want;
}

// Pops the next event TRB (if its cycle bit matches) and advances ERDP.
static bool NextEvent(XHCI* x, XHCI_TRB* out, uint32_t timeoutMs) {
    for (uint32_t i = 0;; i++) {
        volatile XHCI_TRB* t = &x->evRing[x->evDeq];
        uint32_t ctl = t->control;
        if ((ctl & 1) == x->evCycle) {
            Barrier();
            out->param   = t->param;
            out->status  = t->status;
            out->control = ctl;
            if (++x->evDeq == RING_TRBS) { x->evDeq = 0; x->evCycle ^= 1; }
            Wr64(x->rt, RT_ERDP, (uint64_t) &x->evRing[x->evDeq] | (1u << 3)); // bit 3 = clear EHB
            return true;
        }
        if (i >= timeoutMs) return false;
        DelayMs(1);
    }
}

// Allocates zeroed, page-aligned, physically contiguous DMA memory
// (RAM is identity-mapped, so the pointer is also the physical address).
static void* DmaAlloc(uint64_t pages, bool s64) {
    void* p = PFA_RequestContiguous(pages, s64 ? 0 : 0x100000000ULL);
    if (p) MEM_Set(p, 0, pages * MEM_FRAME_SIZE);
    return p;
}

// Waits for the next Command Completion Event. Other events are skipped.
// TODO: Implement transfers.
static bool CmdWait(XHCI* x, uint32_t* code, uint32_t* slot) {
    XHCI_TRB ev;
    while (NextEvent(x, &ev, 2000)) {
        if (TRB_TYPE(ev.control) != EVT_CMD_DONE) continue;
        *code = ev.status >> 24;
        *slot = ev.control >> 24;
        return true;
    }
    return false;
}

// Queues one command TRB, handles the link-TRB wrap and rings doorbell 0.
static void CmdSubmit(XHCI* x, uint64_t param, uint32_t status, uint32_t control) {
    volatile XHCI_TRB* t = &x->cmdRing[x->cmdEnq];
    t->param  = param;
    t->status = status;
    Barrier();
    t->control = control | x->cmdCycle;

    if (++x->cmdEnq == RING_TRBS - 1) {
        volatile XHCI_TRB* link = &x->cmdRing[x->cmdEnq];
        link->control = (TRB_LINK << 10) | TRB_TC | x->cmdCycle;
        x->cmdCycle ^= 1;
        x->cmdEnq = 0;
    }
    Barrier();
    Wr32(x->db, 0, 0);
}


// Maps the controller, resets it, builds the DCBAA, command ring and
// event ring, starts it, sends a NOOP command and lists connected ports.
bool XHCI_Init(PCIDeviceHeader* pci) {
    uint64_t barSize;
    uint64_t barPhys = PCI_ReadBar(pci, 0, &barSize);
    if (barPhys == 0 || barSize == 0) return false;

    volatile uint16_t* pciCmd = &pci->command;
    *pciCmd |= (1u << 1) | (1u << 2);

    XHCI* x = MEM_Malloc(sizeof(XHCI));
    if (!x) return false;
    MEM_Set(x, 0, sizeof(XHCI));
    x->pci = pci;

    x->cap = VMM_MapMMIO(barPhys, barSize);
    if (!x->cap) return false;

    uint32_t capLen = x->cap[CAP_CAPLENGTH];
    uint32_t hcs1 = Rd32(x->cap, CAP_HCSPARAMS1);
    uint32_t hcs2 = Rd32(x->cap, CAP_HCSPARAMS2);
    uint32_t hcc1 = Rd32(x->cap, CAP_HCCPARAMS1);

    x->op = x->cap + capLen;
    x->rt = x->cap + (Rd32(x->cap, CAP_RTSOFF) & ~0x1Fu);
    x->db = x->cap + (Rd32(x->cap, CAP_DBOFF)  & ~0x3u);
    x->maxSlots = hcs1 & 0xFF;
    x->maxPorts = hcs1 >> 24;
    x->s64      = hcc1 & 1;
    x->ctxSize  = (hcc1 & (1u << 2)) ? 64 : 32;

    // Take the controller from whoever used it (firmware) and reset it.
    if (!WaitReg(x->op, OP_USBSTS, STS_CNR, 0, 1000)) return false;
    if (!(Rd32(x->op, OP_USBSTS) & STS_HCH)) {
        Wr32(x->op, OP_USBCMD, Rd32(x->op, OP_USBCMD) & ~CMD_RS);
        if (!WaitReg(x->op, OP_USBSTS, STS_HCH, STS_HCH, 100)) return false;
    }
    Wr32(x->op, OP_USBCMD, CMD_HCRST);
    if (!WaitReg(x->op, OP_USBCMD, CMD_HCRST, 0, 1000)) return false;
    if (!WaitReg(x->op, OP_USBSTS, STS_CNR, 0, 1000))   return false;
    if (!(Rd32(x->op, OP_PAGESIZE) & 1)) return false;

    Wr32(x->op, OP_CONFIG, x->maxSlots);

    // Device context base address array (+ scratchpad buffers if requested)
    x->dcbaa = DmaAlloc(1, x->s64);
    if (!x->dcbaa) return false;
    uint32_t spb = (((hcs2 >> 21) & 0x1F) << 5) | ((hcs2 >> 27) & 0x1F);
    if (spb) {
        uint64_t* arr = DmaAlloc(1, x->s64);
        if (!arr) return false;
        for (uint32_t i = 0; i < spb; i++) {
            void* page = DmaAlloc(1, x->s64);
            if (!page) return false;
            arr[i] = (uint64_t) page;
        }
        x->dcbaa[0] = (uint64_t) arr;
    }
    Wr64(x->op, OP_DCBAAP, (uint64_t) x->dcbaa);

    // Command ring: 255 TRBs + a link TRB back to the start
    x->cmdRing = DmaAlloc(1, x->s64);
    if (!x->cmdRing) return false;
    x->cmdCycle = 1;
    x->cmdRing[RING_TRBS - 1].param   = (uint64_t) x->cmdRing;
    x->cmdRing[RING_TRBS - 1].control = (TRB_LINK << 10) | TRB_TC;
    Wr64(x->op, OP_CRCR, (uint64_t) x->cmdRing | 1);

    // Event ring: one segment of 256 TRBs
    x->evRing = DmaAlloc(1, x->s64);
    XHCI_ERSTEntry* erst = DmaAlloc(1, x->s64);
    if (!x->evRing || !erst) return false;
    x->evCycle = 1;
    erst[0].base = (uint64_t) x->evRing;
    erst[0].size = RING_TRBS;
    Wr32(x->rt, RT_ERSTSZ, 1);
    Wr64(x->rt, RT_ERDP, (uint64_t) x->evRing);
    Wr64(x->rt, RT_ERSTBA, (uint64_t) erst);

    // Run (polling for now, so no INTE / IMAN.IE)
    Wr32(x->op, OP_USBCMD, CMD_RS);
    if (!WaitReg(x->op, OP_USBSTS, STS_HCH, 0, 100)) return false;

    CmdSubmit(x, 0, 0, TRB_CMD_NOOP << 10);
    uint32_t code, slot;
    if (!CmdWait(x, &code, &slot)) { print("xHCI: NOOP timed out\n"); return false; }
    print("xHCI: NOOP completion code %u\n", code);

    DelayMs(50);
    for (uint32_t i = 0; i < x->maxPorts; i++) {
        uint32_t sc = Rd32(x->op, OP_PORTSC(i));
        if (!(sc & PORTSC_PP)) {
            Wr32(x->op, OP_PORTSC(i), (sc & PORTSC_KEEP) | PORTSC_PP);
            continue;
        }
        if (sc & PORTSC_CCS)
            print("xHCI: port %u connected, speed id %u\n", i + 1, (sc >> 10) & 0xF);
    }

    g_xhci = x;
    print("xHCI: %u slots, %u ports\n", x->maxSlots, x->maxPorts);
    return true;
}
