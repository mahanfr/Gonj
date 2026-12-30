#include "../gonj_ipc.h"
#include <stdint.h>

// Handles: 0 spawner, 1 MMIO (R_USE|R_DUP, offsets are physical addresses), 2 DMA,
//          3 receive side of the block endpoint, 4 send side of the terminal endpoint.
// arg = ECAM physical address.
// Scans bus 0 and starts one driver for the first AHCI controller and one for the first xHCI
// controller, each with exactly the capabilities it needs, then exits. (Bridges and other buses
// come later; the structure stays the same.)
#define H_SPAWNER 0
#define H_MMIO    1
#define H_DMA     2
#define H_BLOCK   3
#define H_TERM    4
#define H_NETD    5
#define H_MSI     6

static uint32_t rd32(volatile uint8_t* cfg, uint32_t off) { return *(volatile uint32_t*)(cfg + off); }
static void     wr32(volatile uint8_t* cfg, uint32_t off, uint32_t v) { *(volatile uint32_t*)(cfg + off) = v; }

// Base and size of a memory BAR (32 or 64 bit). Decoding is off while the BAR is probed.
static int read_bar(volatile uint8_t* cfg, uint32_t index, uint64_t* base, uint64_t* size) {
    uint32_t off = 0x10 + 4 * index;
    uint32_t lo = rd32(cfg, off);
    if (lo & 1) return 0;
    int is64 = ((lo >> 1) & 3) == 2;
    uint32_t hi = is64 ? rd32(cfg, off + 4) : 0;
    *base = (lo & 0xFFFFFFF0u) | ((uint64_t) hi << 32);

    volatile uint16_t* cmd = (volatile uint16_t*)(cfg + 4);
    uint16_t saved = *cmd;
    *cmd = saved & (uint16_t) ~7u;
    wr32(cfg, off, 0xFFFFFFFFu);
    uint64_t mask = rd32(cfg, off) & 0xFFFFFFF0u;
    wr32(cfg, off, lo);
    if (is64) {
        wr32(cfg, off + 4, 0xFFFFFFFFu);
        mask |= (uint64_t) rd32(cfg, off + 4) << 32;
        wr32(cfg, off + 4, hi);
    } else {
        mask |= 0xFFFFFFFF00000000ULL;
    }
    *cmd = saved;
    *size = ~mask + 1;
    return *base != 0 && *size != 0;
}

// Starts `driver` for the function at (dev, fn) with: config space, register BAR, a DMA quota
// below 4 GiB, and the given endpoint handle. The BAR size is the driver's argument.
static int start_driver(const char* driver, uint64_t ecam, uint32_t dev, uint32_t fn,
                        volatile uint8_t* cfg, uint32_t barIndex, uint32_t endpointHandle, uint32_t extra) {
    uint64_t base, size;
    if (!read_bar(cfg, barIndex, &base, &size)) {
        gonj_logf("pci: %s: BAR%u is not an assigned memory BAR", driver, barIndex);
        return 0;
    }
    uint64_t cfgPhys = ecam + ((uint64_t) dev << 15) + ((uint64_t) fn << 12);
    int64_t cfgCap = gonj_derive(H_MMIO, cfgPhys, 4096, R_USE | R_DUP);
    int64_t barCap = gonj_derive(H_MMIO, base, size, R_USE | R_DUP);
    int64_t dmaCap = gonj_derive(H_DMA, 0x100000000ULL, 256, R_USE | R_DUP);   // 1 MiB below 4 GiB
    if (cfgCap < 0 || barCap < 0 || dmaCap < 0) {
        gonj_logf("pci: derive failed (%lld %lld %lld)", (long long) cfgCap, (long long) barCap, (long long) dmaCap);
        return 0;
    }
    // the driver sees these as its handles 0..3: config, registers, DMA, its endpoint
    uint32_t handles[5] = { (uint32_t) cfgCap, (uint32_t) barCap, (uint32_t) dmaCap, endpointHandle, extra };
    int64_t pid = gonj_spawn_caps(H_SPAWNER, driver, size, handles, extra == HANDLE_NONE ? 4 : 5);
    gonj_close((int) cfgCap);
    gonj_close((int) barCap);
    gonj_close((int) dmaCap);
    if (pid < 0) { gonj_logf("pci: cannot start %s (%lld)", driver, (long long) pid); return 0; }
    gonj_logf("pci: %s for 00:%02x.%u, registers %llx size %llx", driver, (unsigned) dev, (unsigned) fn,
              (unsigned long long) base, (unsigned long long) size);
    return 1;
}

int gonj_main(uint64_t ecamPhys) {
    volatile uint8_t* ecam = gonj_mmio_map(H_MMIO, ecamPhys, 1 << 20);
    if (!ecam) { gonj_log("pci: cannot map config space"); return 1; }

    int ahci = 0, xhci = 0, netd = 0;
    for (uint32_t dev = 0; dev < 32; dev++) {
        for (uint32_t fn = 0; fn < 8; fn++) {
            volatile uint8_t* cfg = ecam + (dev << 15) + (fn << 12);
            if ((rd32(cfg, 0) & 0xFFFF) == 0xFFFF) { if (fn == 0) break; continue; }

            // class, subclass, prog-if
            uint32_t cls = rd32(cfg, 8) >> 8;
            if (cls == 0x010601 && !ahci)
                ahci = start_driver("ahci", ecamPhys, dev, fn, cfg, 5, H_BLOCK, HANDLE_NONE);
            if (cls == 0x0C0330 && !xhci)
                xhci = start_driver("usb",  ecamPhys, dev, fn, cfg, 0, H_TERM, HANDLE_NONE);
            if (cls == 0x020000 && !netd)
                netd = start_driver("netd", ecamPhys, dev, fn, cfg, 0, H_NETD, (uint32_t) gonj_derive(H_MSI, 0, 1, R_USE | R_DUP));
            if (fn == 0 && !(cfg[0x0E] & 0x80)) break;
        }
    }
    if (!ahci) gonj_log("pci: no AHCI controller started");
    if (!xhci) gonj_log("pci: no xHCI controller started");
    if (!netd) gonj_log("pci: no network controller started");
    return 0;
}

