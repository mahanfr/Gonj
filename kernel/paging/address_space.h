#ifndef PAGING_ADDRESS_SPACE_HEADER
#define PAGING_ADDRESS_SPACE_HEADER

#include <stdbool.h>
#include <stdint.h>
#include "paging.h"

// Virtual memory layout (one PML4 slot = 512 GiB):
//   slot 0        kernel: identity map of RAM, kernel image, framebuffer, ECAM   (shared, supervisor)
//   slots 1..31   USER: every process has its own tables here
//   slot 32       kernel heap (0x1000_0000_0000)                                 (shared, supervisor)
//   slots 64..95  kernel MMIO region from vmm.c (0x2000_0000_0000..)             (shared, supervisor)
// User programs are therefore linked at AS_USER_BASE or above (until the kernel moves to the higher half).
#define AS_USER_FIRST_SLOT 1
#define AS_USER_LAST_SLOT  31
#define AS_USER_BASE       (1ULL << 39)
#define AS_USER_END        (32ULL << 39)

typedef struct {
    PageTable* pml4;
} AddressSpace;

// Call once after InitializeVirtMemory. Pre-creates the shared kernel slots so that
// every address space created afterwards sees later kernel mappings.
bool AS_InitKernel(void);

AddressSpace* AS_Kernel(void);
AddressSpace* AS_Current(void);

AddressSpace* AS_Create(void);
// frees user tables and every VMM_OWNED frame
void          AS_Destroy(AddressSpace* as);
// load CR3
void          AS_Switch(AddressSpace* as);

// Single page, virt/phys page aligned, inside the user range. W^X is enforced; no remapping.
bool AS_Map(AddressSpace* as, uint64_t virt, uint64_t phys, uint32_t flags);
// Zeroed, owned frames. flags: VMM_WRITE and/or VMM_EXEC.
bool AS_AllocPages(AddressSpace* as, uint64_t virt, uint64_t pages, uint32_t flags);
// Kernel writes into an address space with permissions.
bool AS_CopyToUser(AddressSpace* as, uint64_t virt, const void* src, uint64_t len);
bool AS_CopyTo(AddressSpace* as, uint64_t virt, const void* src, uint64_t len);
// Copies out of user memory after checking that ring 3 may read every page involved.
bool AS_CopyFromUser(AddressSpace* as, uint64_t virt, void* dst, uint64_t len);

#endif // !PAGING_ADDRESS_SPACE_HEADER
