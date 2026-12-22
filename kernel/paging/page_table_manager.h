#ifndef PAGE_TABLE_MANAGER_HEADER
#define PAGE_TABLE_MANAGER_HEADER

#include <stdbool.h>
#include <stdint.h>
#include "paging.h"

#define PTM_LARGE_PAGE_SIZE 0x200000ULL
#define VMM_WRITE           (1u << 0)
#define VMM_EXEC            (1u << 1)
#define VMM_NOCACHE         (1u << 2)
#define VMM_USER            (1u << 3)
#define VMM_OWNED           (1u << 4)
#define VMM_WRITETHROUGH    (1u << 5)

typedef struct {
    PageTable* PML4;
} PageTableManager;

void       PTM_Create (PageTable* PLM4Address);
PageTable* PTM_GetRoot(void);
bool PTM_MapMemory   (void* virtualMemory, void* physicalMemory);
bool PTM_MapMemoryEx (void* virt, void* phys, bool uncached);
bool PTM_MapLargePage(void* virt, void* phys);
bool PTM_Map         (void* virt, void* phys, uint32_t flags);
bool PTM_UnmapPage   (void* virt, void** physOut);
bool PTM_GetPhysical (void* virt, uint64_t* physOut);

bool PTM_MapIn            (PageTable* root, void* virt, void* phys, uint32_t flags);
bool PTM_UnmapPageIn      (PageTable* root, void* virt, void** physOut);
bool PTM_GetPhysicalIn    (PageTable* root, void* virt, uint64_t* physOut);
bool PTM_GetUserPhysicalIn(PageTable* root, void* virt, bool write, uint64_t* physOut);
bool PTM_EnsureTopSlot    (PageTable* root, uint64_t slot);
#endif

