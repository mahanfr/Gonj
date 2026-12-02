#ifndef PAGE_TABLE_MANAGER_HEADER
#define PAGE_TABLE_MANAGER_HEADER

#include "paging.h"
typedef struct {
    PageTable* PML4;
} PageTableManager;

void PTM_Create(PageTable* PLM4Address);

void PTM_MapMemoryEx(void* virt, void* phys, bool uncached);
void PTM_MapMemory(void* virtualMemory, void* physicalMemory);

#endif

