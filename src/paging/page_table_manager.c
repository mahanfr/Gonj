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

// Returns the child table at index, allocating, zeroing and linking a
// new one when it does not exist yet.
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

// Returns the existing child table at index, or NULL when the entry is
// absent or holds a large page.
static PageTable* LookupTable(PageTable* parent, uint64_t index) {
    PageDirEntry e = parent->entries[index];
    if (!PDE_GetFlag(&e, PT_PRESENT) || PDE_GetFlag(&e, PT_LARGEPAGES)) return NULL;
    return (PageTable*)(PDE_GetAddress(&e) << 12);
}

// Maps one 4 KiB page with the requested permissions, creating the
// intermediate tables as needed and invalidating stale TLB entries.
bool PTM_Map(void *virt, void *phys, uint32_t flags) {
    uint64_t v = (uint64_t) virt & ~PAGE_MASK;
    uint64_t p = (uint64_t) phys & ~PAGE_MASK;
    PageMapIndexer ix = PMI_Create(v);

    PageTable* pdp = NextTable(g_ptm.PML4, ix.PML4_i);
    if (pdp == NULL) return false;
    PageTable* pd = NextTable(pdp, ix.PDP_i);
    if (pd == NULL) return false;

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
    PDE_SetFlag(&e, PT_READWRITE, (flags & VMM_WRITE) != 0);
    PDE_SetFlag(&e, PT_NX, (flags & VMM_EXEC) == 0);
    if (flags & VMM_NOCACHE) {
        PDE_SetFlag(&e, PT_CACHEDISABLED, true);
        PDE_SetFlag(&e, PT_WRITETHROUGH, true);
    }
    pt->entries[ix.PT_i] = e;

    if (PDE_GetFlag(&old, PT_PRESENT)) Invlpg(v);
    return true;
}


bool PTM_MapMemoryEx(void* virt, void* phys, bool uncached) {
    return PTM_Map(virt, phys, VMM_WRITE | VMM_EXEC | (uncached ? VMM_NOCACHE : 0));
}

bool PTM_MapMemory(void* v, void* p) { return PTM_Map(v, p, VMM_WRITE | VMM_EXEC); }

// Maps a 2 MiB-aligned virtual range to a 2 MiB-aligned physical range
// using a single large-page directory entry.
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

// Clears the PTE for a virtual page, optionally returning the physical
// frame it pointed to, and invalidates the TLB entry.
bool PTM_UnmapPage(void* virt, void** physOut) {
    uint64_t v = (uint64_t) virt & ~PAGE_MASK;
    PageMapIndexer ix = PMI_Create(v);

    PageTable* pdp = LookupTable(g_ptm.PML4, ix.PML4_i);  if (!pdp) return false;
    PageTable* pd  = LookupTable(pdp, ix.PDP_i);          if (!pd)  return false;
    PageTable* pt  = LookupTable(pd, ix.PD_i);            if (!pt)  return false;

    PageDirEntry e = pt->entries[ix.PT_i];
    if (!PDE_GetFlag(&e, PT_PRESENT)) return false;

    if (physOut) *physOut = (void*)(PDE_GetAddress(&e) << 12);
    pt->entries[ix.PT_i].value = 0;
    Invlpg(v);
    return true;
}

// Walks the page tables and translates a virtual address to its physical
// address, handling both 4 KiB and 2 MiB mappings.
bool PTM_GetPhysical(void* virt, uint64_t* physOut) {
    uint64_t v = (uint64_t) virt;
    PageMapIndexer ix = PMI_Create(v);

    PageTable* pdp = LookupTable(g_ptm.PML4, ix.PML4_i);  if (!pdp) return false;
    PageTable* pd  = LookupTable(pdp, ix.PDP_i);          if (!pd)  return false;

    PageDirEntry e = pd->entries[ix.PD_i];
    if (!PDE_GetFlag(&e, PT_PRESENT)) return false;
    if (PDE_GetFlag(&e, PT_LARGEPAGES)) {
        *physOut = (PDE_GetAddress(&e) << 12) + (v & (PTM_LARGE_PAGE_SIZE - 1));
        return true;
    }

    PageTable* pt = (PageTable*)(PDE_GetAddress(&e) << 12);
    e = pt->entries[PMI_Create(v).PT_i];
    if (!PDE_GetFlag(&e, PT_PRESENT)) return false;
    *physOut = (PDE_GetAddress(&e) << 12) + (v & PAGE_MASK);
    return true;
}
