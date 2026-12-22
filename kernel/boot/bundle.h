#ifndef BOOT_BUNDLE_HEADER
#define BOOT_BUNDLE_HEADER

#include <stdbool.h>
#include <stdint.h>

// A flat archive the bootloader loads next to the kernel (bundle.bin on the ESP):
//   header   : "GONJBNDL", u32 version (1), u32 count
//   entries  : count * { char name[32]; u64 offset; u64 size }     (offsets from the start)
//   file data
// Built by tools/mkbundle. It holds the first user programs, since the disk driver
// that would otherwise load them is itself a user program.
typedef struct {
    char           name[32];
    const uint8_t* data;
    uint64_t       size;
} BundleEntry;

bool               Bundle_Init(const void* base, uint64_t size);   // validates everything
uint32_t           Bundle_Count(void);
const BundleEntry* Bundle_At(uint32_t index);
const BundleEntry* Bundle_Find(const char* name);

#endif // !BOOT_BUNDLE_HEADER
