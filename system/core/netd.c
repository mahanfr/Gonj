#include "stdbool.h"
#include "../gonj_ipc.h"
#include <stdint.h>

#define DMA_BYTES         (21 * 4096) // 84 KiB
#define NUM_TX_DESC       8
#define NUM_RX_DESC       32
#define TX_RING_BUF_SIZE  (NUM_TX_DESC * 16)
#define RX_RING_BUF_SIZE  (NUM_RX_DESC * 16)
#define TX_BUF_SIZE       (NUM_TX_DESC * 2048) // 16 KiB
#define RX_BUF_SIZE       (NUM_RX_DESC * 2048) // 64 KiB

#define REG_CTRL     0x0000
#define REG_STAT     0x0008
#define REG_EEPROM   0x0014
#define REG_IMC      0x00D8
#define REG_RCTL     0x0100
#define REG_TCTL     0x0400
#define REG_TIPG     0x0410
#define REG_RDBAL    0x2800
#define REG_RDBAH    0x2804
#define REG_RDLEN    0x2808
#define REG_RDH      0x2810
#define REG_RDT      0x2818
#define REG_TDBAL    0x3800
#define REG_TDBAH    0x3804
#define REG_TDLEN    0x3808
#define REG_TDH      0x3810
#define REG_TDT      0x3818
#define REG_MTA      0x5200
#define REG_RAL0     0x5400
#define REG_RAH0     0x5404

#define TCTL_EN      (1u << 1)
#define TCTL_PSP     (1u << 3)
#define TCTL_CT      (0x0F << 4)
#define TCTL_COLD    (0x40 << 12)

#define RCTL_EN      (1u << 1)
#define RCTL_BAM     (1u << 15)
#define RCTL_SECRC   (1u << 26)

#define CTRL_SLU     (1u << 6)
#define CTRL_RST     (1u << 26)

#define CMD_EOP      (1 << 0)    // End of Packet
#define CMD_IFCS     (1 << 1)    // Insert FCS
#define CMD_IC       (1 << 2)    // Insert Checksum
#define CMD_RS       (1 << 3)    // Report Status
#define CMD_RPS      (1 << 4)    // Report Packet Sent
#define CMD_VLE      (1 << 6)    // VLAN Packet Enable
#define CMD_IDE      (1 << 7)    // Interrupt Delay Enable

#define H_CFG  0
#define H_BAR  1
#define H_DMA  2

typedef struct {
    volatile uint64_t addr;
    volatile uint16_t length;
    volatile uint16_t checksum;
    volatile uint8_t status;
    volatile uint8_t errors;
    volatile uint16_t special;
} __attribute__((packed)) e1000_rx_desc;

typedef struct {
    volatile uint64_t addr;
    volatile uint16_t length;
    volatile uint8_t cso;
    volatile uint8_t cmd;
    volatile uint8_t status;
    volatile uint8_t css;
    volatile uint16_t special;
} __attribute__((packed)) e1000_tx_desc;

typedef struct {
    // MMIO Base Address
    volatile uint8_t* mem_base;
    // A flag indicating if eeprom exists
    bool eeprom_exists;
    // A buffer for storing the mack address
    uint64_t macAddr;
    // Transmit Ring Buffers
    e1000_tx_desc* tx_ring;
    // Receive Ring Buffers
    e1000_rx_desc* rx_ring;
    // Current Transmit Descriptor Buffer
    uint16_t tx_cur;
    // Current Receive Descriptor Buffer
    uint16_t rx_cur;
    // Virtual memory
    uint8_t* dma;
} E1000;

static E1000 g_device = {0};

static uint32_t Rd32(volatile uint8_t* base, uint32_t off) {
    return *(volatile uint32_t*)(base + off); }
static void Wr32(volatile uint8_t* base, uint32_t off, uint32_t v) { *(volatile uint32_t*)(base + off) = v; }
static void Wr64(volatile uint8_t* base, uint32_t off, uint64_t v) { Wr32(base, off, (uint32_t) v); Wr32(base, off + 4, (uint32_t)(v >> 32)); }

static void writeCommand(E1000* device, uint16_t p_address, uint32_t p_value) {
    Wr32(device->mem_base, p_address, p_value);
}

static uint32_t readCommand(E1000* device, uint16_t p_address) {
    return Rd32(device->mem_base, p_address);
}

static bool InitDevice(uint64_t barSize) {
    volatile uint16_t* cfg = gonj_mmio_map(H_CFG, 0, 4096);
    if (!cfg) { gonj_log("netd: cannot map config space"); return false; }
    cfg[2] |= (1u << 1) | (1u << 2);

    volatile uint8_t* mmio = gonj_mmio_map(H_BAR, 0, barSize);
    if (!mmio) { gonj_log("netd: cannot map registers"); return false; }
    g_device.mem_base = mmio;
    g_device.eeprom_exists = false;
    return true;
}

static bool DetectEEProm(E1000* dev) {
    uint32_t val = 0;
    writeCommand(dev, REG_EEPROM, 0x1);
    for(int i = 0; i < 1000 && !dev->eeprom_exists; i++) {
        val = readCommand(dev, REG_EEPROM);
        if(val & 0x10) dev->eeprom_exists = true;
        else dev->eeprom_exists = false;
    }
    return dev->eeprom_exists;
}

uint32_t EEPromRead(E1000* dev, uint8_t addr) {
    uint16_t data = 0;
    uint32_t tmp = 0;
    if (dev->eeprom_exists) {
        writeCommand(dev, REG_EEPROM, (1) | ((uint32_t)(addr) << 8));
        while(!((tmp = readCommand(dev, REG_EEPROM)) & (1 << 4)));
    } else {
        writeCommand(dev, REG_EEPROM, (1) | ((uint32_t)(addr) << 2));
        while(!((tmp = readCommand(dev, REG_EEPROM)) & (1 << 1)));
    }
    data = (uint16_t)((tmp >> 16) & 0xFFFF);
    return data;
}

static bool ReadMacAddress(E1000* dev) {
    uint64_t mac = 0;
    if (dev->eeprom_exists) {
        uint64_t temp;
        temp = EEPromRead(dev, 0);
        mac |= temp & 0xFFFF;
        temp = EEPromRead(dev, 1);
        mac |= (temp & 0xFFFF) << 16;
        temp = EEPromRead(dev, 2);
        mac |= (temp & 0xFFFF) << 32;
    } else mac = *(volatile uint64_t*)(g_device.mem_base + 0x5400);
    gonj_logf("e1000: %02lx:%02lx:%02lx:%02lx:%02lx:%02lx",
              mac & 0xFF, (mac >> 8) & 0xFF, (mac >> 16) & 0xFF, (mac >> 24) & 0xFF,
              (mac >> 32) & 0xFF, (mac >> 40) & 0xFF);
    dev->macAddr = mac & 0xFFFFFFFFFFFF;
    return true;
}

/* putting the NIC into a known state before using it. All registers are offsets from your mapped BAR0.
 * Write 0xFFFFFFFF to IMC (0x00D8). This disables all of the card’s interrupts.
 * Set the RST bit (bit 26) in CTRL (0x0000). This resets the card and clears whatever the firmware left configured. Wait a few ms, until the bit reads 0.
 * Write IMC again, because the reset may re-enable interrupts.
 * Set SLU, “set link up” (bit 6 of CTRL), so the MAC is allowed to bring up the link.
 * Write 0 to the 128 32-bit entries of MTA (from 0x5200). This is the multicast filter, which should be empty.
 * Read RAL0/RAH0 (0x5400/0x5404). They should hold your MAC, with bit 31 of RAH0 (address valid) set, so the card accepts frames sent to you.
 * Done when bit 1 of STATUS (0x0008) is 1, meaning link up. It can take a few seconds on real hardware, so poll with a timeout.
 * */
static bool SetLinkUp(E1000* dev) {
    writeCommand(dev, REG_IMC, 0xFFFFFFFF);
    writeCommand(dev, REG_CTRL, readCommand(dev, REG_CTRL) | CTRL_RST);
    uint32_t ctrl = 0;
    for (int i = 0; i < 100; i++) {
        gonj_sleep(10);
        ctrl = readCommand(dev, REG_CTRL);
        if (!(ctrl & CTRL_RST)) break;
    }
    if (ctrl & CTRL_RST) {
        gonj_log("netd: CTRL.RST bit never cleared 1s");
        return false;
    };
    writeCommand(dev, REG_IMC, 0xFFFFFFFF);
    writeCommand(dev, REG_CTRL, ctrl | CTRL_SLU);
    for (int i = 0; i < 128; i++) {
        writeCommand(dev, REG_MTA + i * 4, 0);
    }
    uint32_t mac0 = readCommand(dev, REG_RAL0);
    uint32_t mac1 = readCommand(dev, REG_RAH0);
    uint64_t mac = mac0 | ((uint64_t)(mac1 & 0xFFFF) << 32);

    if (dev->macAddr == 0) dev->macAddr = mac & 0xFFFFFFFFFFFF;
    else if (mac != dev->macAddr) {
        gonj_log("netd: invalid MAC Address read form RAL0/RAH0");
        return false;
    }
    if (!(mac1 & (1u << 31))) {
        gonj_log("netd: RAL0/RAH0 address is invalid");
        return false;
    }
    for (int i = 0; i < 1000; i++) {
        uint32_t status = readCommand(dev, REG_STAT);
        if (status & 0x02) return true;
        gonj_sleep(10);
    }
    return false;
}

static void SetupTXRing(E1000* dev, uint64_t phys) {
    dev->tx_ring = (e1000_tx_desc*) dev->dma;
    for (int i = 0; i < NUM_TX_DESC; i++)
        dev->tx_ring[i].addr = phys + 4096 + i * 2048;
    writeCommand(dev, REG_TDBAL, (uint32_t) phys);
    writeCommand(dev, REG_TDBAH, (uint32_t)(phys >> 32));

    writeCommand(dev, REG_TDLEN, 128);
    writeCommand(dev, REG_TDH, 0);
    writeCommand(dev, REG_TDT, 0);

    writeCommand(dev, REG_TIPG, 0x0060200A);
    writeCommand(dev, REG_TCTL, TCTL_EN | TCTL_PSP | TCTL_CT | TCTL_COLD);
}

static void SetupRXRing(E1000* dev, uint64_t phys) {
    uint32_t offset = TX_RING_BUF_SIZE;
    dev->rx_ring = (e1000_rx_desc*)(dev->dma + offset);
    for (int i = 0; i < NUM_RX_DESC; i++) {
        dev->rx_ring[i].addr = phys + 4096 + TX_BUF_SIZE + i * 2048;
        dev->rx_ring[i].status = 0;
    }
    uint64_t ring = phys + offset;
    writeCommand(dev, REG_RDBAL, (uint32_t) ring);
    writeCommand(dev, REG_RDBAH, (uint32_t)(ring >> 32));
    writeCommand(dev, REG_RDLEN, RX_RING_BUF_SIZE);
    writeCommand(dev, REG_RDH, 0);
    writeCommand(dev, REG_RDT, NUM_RX_DESC - 1);
    dev->rx_cur = 0;
    writeCommand(dev, REG_RCTL, RCTL_EN | RCTL_BAM | RCTL_SECRC);
}

static bool StartDevice(void) {
    E1000 *dev = &g_device;
    if (!DetectEEProm(dev)) gonj_log("netd: Failed to detect eeprom");
    if (!ReadMacAddress(dev)) {
        gonj_log("netd: Failed to read the Mac address");
        return false;
    }
    if (!SetLinkUp(dev)) {return false;}
    uint64_t phys;
    dev->dma = gonj_dma_alloc(H_DMA, DMA_BYTES, &phys);
    if (!dev->dma) {gonj_log("netd: cannot allocate DMA memory"); return false; }
    SetupTXRing(dev, phys);
    SetupRXRing(dev, phys);

    return true;
}

static bool SendPacket(E1000* dev, const void* p_data, uint16_t length) {
    if (length > 2048) {
        gonj_log("netd: Packet should not be Bigger than 2KiB");
        return false;
    }
    uint8_t* buf = dev->dma + 4096 + dev->tx_cur * 2048;
    memcpy(buf, p_data, length);
    dev->tx_ring[dev->tx_cur].length = length;
    dev->tx_ring[dev->tx_cur].status = 0;
    dev->tx_ring[dev->tx_cur].cmd    = CMD_EOP | CMD_IFCS | CMD_RS;
    uint8_t old_cur = dev->tx_cur;
    dev->tx_cur = (dev->tx_cur + 1) % NUM_TX_DESC;
    writeCommand(dev, REG_TDT, dev->tx_cur);
    for(int i = 0; i < 10000; i++) {
        if (dev->tx_ring[old_cur].status & 0xff) return true;
        gonj_sleep(1);
    }
    gonj_log("netd: Packet Send Timeout ater 10s");
    return false;
}

static bool HandleReceive(E1000* dev) {
    bool got_packet = false;
    for (int i = 0; i < NUM_RX_DESC; i++) {
        e1000_rx_desc* d = &dev->rx_ring[dev->rx_cur];
        if (!(d->status & 0x01)) break;                  // DD

        if ((d->status & 0x02) && !d->errors) {          // EOP, no errors
            uint8_t* b = dev->dma + 4096 + TX_BUF_SIZE + dev->rx_cur * 2048;
            gonj_logf("netd: rx %u bytes from %02x:%02x:%02x:%02x:%02x:%02x type %02x%02x",
                      (unsigned) d->length, b[6], b[7], b[8], b[9], b[10], b[11], b[12], b[13]);
            got_packet = true;
        }
        d->status = 0;
        writeCommand(dev, REG_RDT, dev->rx_cur);
        dev->rx_cur = (dev->rx_cur + 1) % NUM_RX_DESC;
    }
    return got_packet;
}

int gonj_main(uint64_t barsize) {
    if (!InitDevice(barsize)) return -1;
    if (!StartDevice())       return -1;
    gonj_log("network driver Started!");

    // ----- TEST -----
    uint8_t frame[60] = {0};
    memset(frame, 0xFF, 6);
    memcpy(frame + 6, &g_device.macAddr, 6);
    frame[12] = 0x88; frame[13] = 0xB5;
    memcpy(frame + 14, "hello from gonj", 15);
    if (SendPacket(&g_device, frame, sizeof(frame))) gonj_log("netd: test frame sent");

    uint8_t arp[60] = {0};
    memset(arp, 0xFF, 6);
    memcpy(arp + 6, &g_device.macAddr, 6);
    const uint8_t hdr[] = {0x08,0x06, 0,1, 0x08,0, 6, 4, 0,1};
    memcpy(arp + 12, hdr, sizeof(hdr));
    memcpy(arp + 22, &g_device.macAddr, 6);
    const uint8_t src_ip[] = {10,0,2,15}, dst_ip[] = {10,0,2,2};
    memcpy(arp + 28, src_ip, 4);
    memcpy(arp + 38, dst_ip, 4);

    bool got = false;
    if (SendPacket(&g_device, arp, sizeof(arp)))
        for (int i = 0; i < 1000 && !got; i++) {
            got = HandleReceive(&g_device);
            if (!got) gonj_sleep(1);
        }
    gonj_log(got ? "netd: RX test passed" : "netd: RX test FAILED");

    for(;;) {
        gonj_sleep(1);
    }
    return 0;
}
