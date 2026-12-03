#include "page_table_manager.h"
#include "page_frame_allocator.h"
#include "page_map_indexer.h"
#include "paging.h"
#include "../memory.h"
#include <stdint.h>
#include <stdbool.h>

#define PAGE_MASK ((uint64_t) (MEM_FRAME_SIZE - 1))

static PageTableManager g_ptm;

static void Invlpg(uint64_t address) {
    asm volatile("invlpg (%0)" : : "r"(address) : "memory");
}
void PTM_Create(PageTable* pml4) { g_ptm.PML4 = pml4; }

static PageTable* NextTable(PageTable* parent, uint64_t index) {
    PageDirEntry e = parent->entries[index];
    if (PDE_GetFlag(&e, PT_PRESENT)) {
        return (PageTable*)(PDE_GetAddress(&e) << 12);
    }

    PageTable* table = (PageTable*) PFA_RequestPage();
    if (table == NULL) return NULL;
    MEM_Set(table, 0, MEM_FRAME_SIZE);

    e.value = 0;
    PDE_SetAddress(&e, (uint64_t) table >> 12);
    PDE_SetFlag(&e, PT_PRESENT, true);
    PDE_SetFlag(&e, PT_READWRITE, true);
    parent->entries[index] = e;
    return table;
}

bool PTM_MapMemoryEx(void* virt, void* phys, bool uncached) {
    uint64_t v = (uint64_t) virt & ~PAGE_MASK;
    uint64_t p = (uint64_t) phys & ~PAGE_MASK;
    PageMapIndexer ix = PMI_Create(v);

    PageTable* pdp = NextTable(g_ptm.PML4, ix.PML4_i);
    if (pdp == NULL) return false;
    PageTable* pd = NextTable(pdp, ix.PDP_i);
    if (pd == NULL) return false;

    // A 2 MB page already covers this address: fine if it maps the same physical page
    PageDirEntry pdEntry = pd->entries[ix.PD_i];
    if (PDE_GetFlag(&pdEntry, PT_PRESENT) && PDE_GetFlag(&pdEntry, PT_LARGEPAGES)) {
        uint64_t base = PDE_GetAddress(&pdEntry) << 12;
        return base + (v & (PTM_LARGE_PAGE_SIZE - 1)) == p;
    }

    PageTable* pt = NextTable(pd, ix.PD_i);
    if (pt == NULL) return false;

    PageDirEntry old = pt->entries[ix.PT_i];
    PageDirEntry e;
    e.value = 0;
    PDE_SetAddress(&e, p >> 12);
    PDE_SetFlag(&e, PT_PRESENT, true);
    PDE_SetFlag(&e, PT_READWRITE, true);
    if (uncached) {
        PDE_SetFlag(&e, PT_CACHEDISABLED, true);
        PDE_SetFlag(&e, PT_WRITETHROUGH, true);
    }
    pt->entries[ix.PT_i] = e;

    if (PDE_GetFlag(&old, PT_PRESENT)) Invlpg(v);
    return true;
}

bool PTM_MapMemory(void* v, void* p) { return PTM_MapMemoryEx(v, p, false); }

bool PTM_MapLargePage(void* virt, void* phys) {
    uint64_t v = (uint64_t) virt;
    uint64_t p = (uint64_t) phys;
    if ((v | p) & (PTM_LARGE_PAGE_SIZE - 1)) return false;

    PageMapIndexer ix = PMI_Create(v);
    PageTable* pdp = NextTable(g_ptm.PML4, ix.PML4_i);
    if (pdp == NULL) return false;
    PageTable* pd = NextTable(pdp, ix.PDP_i);
    if (pd == NULL) return false;

    PageDirEntry old = pd->entries[ix.PD_i];
    if (PDE_GetFlag(&old, PT_PRESENT) && !PDE_GetFlag(&old, PT_LARGEPAGES)) {
        return false;
    }

    PageDirEntry e;
    e.value = 0;
    PDE_SetAddress(&e, p >> 12);
    PDE_SetFlag(&e, PT_PRESENT, true);
    PDE_SetFlag(&e, PT_READWRITE, true);
    PDE_SetFlag(&e, PT_LARGEPAGES, true);
    pd->entries[ix.PD_i] = e;

    if (PDE_GetFlag(&old, PT_PRESENT)) Invlpg(v);
    return true;
}
