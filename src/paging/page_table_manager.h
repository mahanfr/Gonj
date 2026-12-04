#ifndef PAGE_TABLE_MANAGER_HEADER
#define PAGE_TABLE_MANAGER_HEADER

#include <stdbool.h>
#include <stdint.h>
#include "paging.h"

#define PTM_LARGE_PAGE_SIZE 0x200000ULL
#define VMM_WRITE           (1u << 0)
#define VMM_EXEC            (1u << 1)
#define VMM_NOCACHE         (1u << 2)

typedef struct {
    PageTable* PML4;
} PageTableManager;

void PTM_Create      (PageTable* PLM4Address);
bool PTM_MapMemory   (void* virtualMemory, void* physicalMemory);
bool PTM_MapMemoryEx (void* virt, void* phys, bool uncached);
bool PTM_MapLargePage(void* virt, void* phys);
bool PTM_Map         (void* virt, void* phys, uint32_t flags);
bool PTM_UnmapPage   (void* virt, void** physOut);
bool PTM_GetPhysical (void* virt, uint64_t* physOut);

#endif

