#ifndef PAGE_TABLE_MANAGER_HEADER
#define PAGE_TABLE_MANAGER_HEADER

#include <stdbool.h>
#include <stdint.h>
#include "paging.h"

#define PTM_LARGE_PAGE_SIZE 0x200000ULL

typedef struct {
    PageTable* PML4;
} PageTableManager;

void PTM_Create(PageTable* PLM4Address);
bool PTM_MapMemory(void* virtualMemory, void* physicalMemory);
bool PTM_MapMemoryEx(void* virt, void* phys, bool uncached);
bool PTM_MapLargePage(void* virt, void* phys);

#endif

