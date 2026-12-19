#include "gonj_ipc.h"

// Handle 0: MMIO capability for the first megabyte of PCI config space (bus 0) and nothing else.
// A first taste of a user-space PCI manager: it only reads, but it does it without the kernel.
int gonj_main(uint64_t arg) {
    (void) arg;
    volatile uint8_t* ecam = gonj_mmio_map(0, 0, 1 << 20);
    if (!ecam) { gonj_log("pcilist: cannot map config space"); return 1; }

    int found = 0;
    for (uint32_t dev = 0; dev < 32; dev++) {
        for (uint32_t fn = 0; fn < 8; fn++) {
            volatile uint8_t* cfg = ecam + (dev << 15) + (fn << 12);
            uint32_t id = *(volatile uint32_t*) cfg;
            if ((id & 0xFFFF) == 0xFFFF) { if (fn == 0) break; continue; }
            // class, subclass, progIF
            uint32_t cls = *(volatile uint32_t*)(cfg + 8) >> 8;
            gonj_logf("pci 00:%02x.%u  %04x:%04x  class %06x", (unsigned) dev, (unsigned) fn,
                      (unsigned)(id & 0xFFFF), (unsigned)(id >> 16), (unsigned) cls);
            found++;
            // single-function device
            if (fn == 0 && !(cfg[0x0E] & 0x80)) break;
        }
    }
    gonj_logf("pcilist: %d functions on bus 0", found);

    // the capability really is limited to what init derived
    void* other = gonj_mmio_map(0, 1 << 20, 4096);
    gonj_logf("pcilist: mapping outside the capability %s", other ? "ALLOWED (bug)" : "refused");
    return 0;
}
