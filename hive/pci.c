#include "gonj_ipc.h"
#include <stdint.h>

// Handles: 0 spawner, 1 MMIO (R_USE|R_DUP, offsets are physical addresses),
//          2 DMA, 3 receive side of the block endpoint.  arg = ECAM physical address.
// Scans bus 0, starts a driver for the first AHCI controller with exactly the capabilities
// it needs, then exits. (Bridges and other buses come later, the structure stays the same.)
#define H_SPAWNER 0
#define H_MMIO    1
#define H_DMA     2
#define H_BLOCK   3

static uint32_t rd32(volatile uint8_t* cfg, uint32_t off) { return *(volatile uint32_t*)(cfg + off); }
static void     wr32(volatile uint8_t* cfg, uint32_t off, uint32_t v) { *(volatile uint32_t*)(cfg + off) = v; }

// Size of a 32-bit memory BAR, 0 if it isn't one. Decoding is off while the BAR is probed.
static uint64_t bar_size(volatile uint8_t* cfg, uint32_t off) {
    volatile uint16_t* cmd = (volatile uint16_t*)(cfg + 4);
    uint16_t saved = *cmd;
    *cmd = saved & (uint16_t) ~7u;
    uint32_t orig = rd32(cfg, off);
    wr32(cfg, off, 0xFFFFFFFFu);
    uint32_t mask = rd32(cfg, off);
    wr32(cfg, off, orig);
    *cmd = saved;
    if (mask == 0 || mask == 0xFFFFFFFFu) return 0;
    return (uint64_t)(~(mask & 0xFFFFFFF0u) + 1u);
}

static int start_ahci(uint64_t ecam, uint32_t dev, uint32_t fn, volatile uint8_t* cfg) {
    uint32_t bar5 = rd32(cfg, 0x24);
    if ((bar5 & 1) || ((bar5 >> 1) & 3) == 2) { gonj_log("pci: AHCI BAR5 is not a 32-bit memory BAR"); return 0; }
    uint64_t base = bar5 & 0xFFFFFFF0u;
    uint64_t size = bar_size(cfg, 0x24);
    if (base == 0 || size == 0) { gonj_log("pci: AHCI BAR5 not assigned by firmware"); return 0; }

    uint64_t cfgPhys = ecam + ((uint64_t) dev << 15) + ((uint64_t) fn << 12);
    int64_t cfgCap = gonj_derive(H_MMIO, cfgPhys, 4096, R_USE | R_DUP);
    int64_t barCap = gonj_derive(H_MMIO, base, size, R_USE | R_DUP);
    // 1 MiB below 4 GiB
    int64_t dmaCap = gonj_derive(H_DMA, 0x100000000ULL, 256, R_USE | R_DUP);
    if (cfgCap < 0 || barCap < 0 || dmaCap < 0) {
        gonj_logf("pci: derive failed (%lld %lld %lld)", (long long) cfgCap, (long long) barCap, (long long) dmaCap);
        return 0;
    }

    // the driver sees these as its handles 0..3: config, registers, DMA, block endpoint
    uint32_t handles[4] = { (uint32_t) cfgCap, (uint32_t) barCap, (uint32_t) dmaCap, H_BLOCK };
    int64_t pid = gonj_spawn_caps(H_SPAWNER, "ahci", size, handles, 4);
    gonj_close((int) cfgCap);
    gonj_close((int) barCap);
    gonj_close((int) dmaCap);
    if (pid < 0) { gonj_logf("pci: cannot start ahci (%lld)", (long long) pid); return 0; }
    gonj_logf("pci: AHCI at 00:%02x.%u, registers %llx size %llx -> driver started",
              (unsigned) dev, (unsigned) fn, (unsigned long long) base, (unsigned long long) size);
    return 1;
}

int gonj_main(uint64_t ecamPhys) {
    // bus 0
    volatile uint8_t* ecam = gonj_mmio_map(H_MMIO, ecamPhys, 1 << 20);
    if (!ecam) { gonj_log("pci: cannot map config space"); return 1; }

    int started = 0;
    for (uint32_t dev = 0; dev < 32 && !started; dev++) {
        for (uint32_t fn = 0; fn < 8 && !started; fn++) {
            volatile uint8_t* cfg = ecam + (dev << 15) + (fn << 12);
            uint32_t id = rd32(cfg, 0);
            if ((id & 0xFFFF) == 0xFFFF) { if (fn == 0) break; continue; }

            // class, subclass, prog-if
            uint32_t cls = rd32(cfg, 8) >> 8;
            if (cls == 0x010601) started = start_ahci(ecamPhys, dev, fn, cfg);
            if (fn == 0 && !(cfg[0x0E] & 0x80)) break;
        }
    }
    if (!started) gonj_log("pci: no AHCI controller started");
    return started ? 0 : 1;
}
