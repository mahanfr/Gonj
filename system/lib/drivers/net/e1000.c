#include "e1000.h"

#define REG_ICR  0x00C0
#define REG_IMS  0x00D0
#define RX_IRQS  ((1u << 2) | (1u << 4) | (1u << 6) | (1u << 7))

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

static bool InitDevice(E1000* dev, uint64_t barSize) {
    volatile uint16_t* cfg = gonj_mmio_map(H_CFG, 0, 4096);
    if (!cfg) { gonj_log("netd: cannot map config space"); return false; }
    cfg[2] |= (1u << 1) | (1u << 2);

    volatile uint8_t* mmio = gonj_mmio_map(H_BAR, 0, barSize);
    if (!mmio) { gonj_log("netd: cannot map registers"); return false; }
    dev->mem_base = mmio;
    dev->eeprom_exists = false;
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

static uint32_t EEPromRead(E1000* dev, uint8_t addr) {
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
    } else mac = readCommand(dev, REG_RAL0) | ((uint64_t) readCommand(dev, REG_RAH0) << 32);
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

static bool StartDevice(E1000* dev) {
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

bool e1000_init(E1000 *dev, int cfg, int bar, uint64_t barSize, int dma) {
    if (!InitDevice(dev, barSize)) return false;
    if (!StartDevice(dev))         return false;
    return true;
}

bool e1000_send(E1000* dev, const void* frame, uint16_t len) {
    return SendPacket(dev, frame, len);
}

int e1000_receive(E1000* dev, uint8_t* out, uint16_t cap) {
    for (;;) {
        e1000_rx_desc* d = &dev->rx_ring[dev->rx_cur];
        if (!(d->status & 0x01)) return 0;

        int n = 0;
        uint16_t len = d->length;
        if ((d->status & 0x02) && !d->errors && len <= cap) {
            memcpy(out, dev->dma + 4096 + TX_BUF_SIZE + dev->rx_cur * 2048, len);
            n = len;
        }
        d->status = 0;
        writeCommand(dev, REG_RDT, dev->rx_cur);
        dev->rx_cur = (dev->rx_cur + 1) % NUM_RX_DESC;
        if (n) return n;
    }
}

bool e1000_enable_irq(E1000* dev, int pool, int ep, uint64_t bits) {
    volatile uint8_t* cfg = gonj_mmio_map(H_CFG, 0, 4096);
    if (!cfg || !(cfg[0x06] & 0x10)) return false;

    uint8_t cap = cfg[0x34] & 0xFC;
    while (cap && cfg[cap] != 0x05) cap = cfg[cap + 1] & 0xFC;
    if (!cap) return false;

    gonj_msi msi;
    if (gonj_irq_msi(pool, ep, bits, &msi) < 0) return false;

    volatile uint16_t* ctrl = (volatile uint16_t*)(cfg + cap + 2);
    bool is64 = *ctrl & (1u << 7);
    *(volatile uint32_t*)(cfg + cap + 4) = (uint32_t) msi.addr;
    if (is64) *(volatile uint32_t*)(cfg + cap + 8) = (uint32_t)(msi.addr >> 32);
    *(volatile uint16_t*)(cfg + cap + (is64 ? 12 : 8)) = (uint16_t) msi.data;
    *ctrl = (uint16_t)((*ctrl & ~(7u << 4)) | 1u);
    return true;
}

void e1000_irq_begin(E1000* dev) {
    writeCommand(dev, REG_IMC, 0xFFFFFFFF);
    writeCommand(dev, REG_ICR, readCommand(dev, REG_ICR));
}

void e1000_irq_end(E1000* dev) { writeCommand(dev, REG_IMS, RX_IRQS); }
