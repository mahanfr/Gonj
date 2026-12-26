#include "stdbool.h"
#include "../gonj_ipc.h"
#include <stdint.h>

#define E1000_NUM_RX_DESC 32
#define E1000_NUM_TX_DESC 8

#define REG_EEPROM        0x0014

#define H_CFG 0
#define H_BAR 1



typedef struct {
    volatile uint64_t addr;
    volatile uint16_t length;
    volatile uint16_t checksum;
    volatile uint8_t status;
    volatile uint8_t errors;
    volatile uint16_t special;
} __attribute__((packed)) E1000RxDesc;

typedef struct {
    volatile uint64_t addr;
    volatile uint16_t length;
    volatile uint8_t cso;
    volatile uint8_t cmd;
    volatile uint8_t status;
    volatile uint8_t css;
    volatile uint16_t special;
} __attribute__((packed)) E1000TxDesc;

typedef struct {
    // MMIO Base Address
    volatile uint8_t* mem_base;
    // A flag indicating if eeprom exists
    bool eerprom_exists;
    // A buffer for storing the mack address
    uint64_t macAddr;
    // Receive Descriptor Buffers
    E1000RxDesc *rx_descs[E1000_NUM_RX_DESC];
    // Transmit Descriptor Buffers
    E1000TxDesc *tx_descs[E1000_NUM_TX_DESC];
    // Current Receive Descriptor Buffer
    uint16_t rx_cur;
    // Current Transmit Descriptor Buffer
    uint16_t tx_cur;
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
    g_device.eerprom_exists = false;
    return true;
}

static bool DetectEERProm(E1000* dev) {
    uint32_t val = 0;
    writeCommand(dev, REG_EEPROM, 0x1);
    for(int i = 0; i < 1000 && !dev->eerprom_exists; i++) {
        val = readCommand(dev, REG_EEPROM);
        if(val & 0x10) dev->eerprom_exists = true;
        else dev->eerprom_exists = false;
    }
    return dev->eerprom_exists;
}

static bool ReadMacAddress(E1000* device) {
    uint64_t mac = 0;
    mac = *(volatile uint64_t*)(g_device.mem_base + 0x5400);
    // gonj_logf("e1000: %02lx:%02lx:%02lx:%02lx:%02lx:%02lx",
    //           mac & 0xFF, (mac >> 8) & 0xFF, (mac >> 16) & 0xFF, (mac >> 24) & 0xFF,
    //           (mac >> 32) & 0xFF, (mac >> 40) & 0xFF);
    device->macAddr = mac;
    return true;
}

static bool StartDevice(void) {
    E1000 *dev = &g_device;
    if (!DetectEERProm(dev)) {
        gonj_log("netd: Failed to detect eeprom");
        return false;
    }
    if (!ReadMacAddress(dev)) {
        gonj_log("netd: Failed to read the Mac address");
        return false;
    }
    return true;
}

int gonj_main(uint64_t barsize) {
    if (!InitDevice(barsize)) return -1;
    if (!StartDevice())       return -1;
    gonj_log("network driver Started!");
    return 0;
}
