#ifndef BOOTINFO_H
#define BOOTINFO_H

#include <stdint.h>

// The kernel maps one read-only page with this at BOOTINFO_VA in init and passes the address
// as init's argument. Same layout as src/ipc/bootinfo.h in the kernel.
#define BOOTINFO_VA 0x8080000000ULL

typedef struct {
    uint64_t ecam;                      // PCI config space (0 if ACPI has no MCFG)
    uint64_t fbBase, fbSize;            // framebuffer, also init's handle 6 (MMIO)
    uint32_t width, height, pitch;      // pitch in pixels
    uint32_t pad;
} BootInfo;

#endif
