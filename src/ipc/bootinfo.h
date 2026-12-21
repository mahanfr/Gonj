#ifndef IPC_BOOTINFO_HEADER
#define IPC_BOOTINFO_HEADER

#include <stdint.h>
#include "../boot/uefi_data.h"
#include "../sched/sched.h"

// Same layout as hive/bootinfo.h. A read-only page with this is mapped into init at
// BOOTINFO_VA, and init also gets the framebuffer as an MMIO capability (handle 6).
#define BOOTINFO_VA 0x8080000000ULL

typedef struct {
    uint64_t ecam;
    uint64_t fbBase, fbSize;
    uint32_t width, height, pitch;
    uint32_t pad;
} BootInfo;

// Call after Hw_GrantRoot(init), so the framebuffer capability becomes handle 6.
void Boot_GrantInfo(Process* init, const UEFIBootData* boot, uint64_t ecam);

#endif
