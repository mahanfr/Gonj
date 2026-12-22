#include "vmm.h"
#include "../memory.h"
#include "../paging/page_frame_allocator.h"
#include "../paging/page_table_manager.h"

#define VMM_REGION_BASE 0x0000200000000000ULL
#define VMM_REGION_END  0x0000300000000000ULL

static uint64_t g_nextVirt = VMM_REGION_BASE;

// Bump-allocates a virtual range with one guard page before it and
// returns NULL once the virtual region is exhausted.
static void* ReserveRange(uint64_t pages) {
    uint64_t base = g_nextVirt + MEM_FRAME_SIZE;
    uint64_t next = base + (pages + 1) * MEM_FRAME_SIZE;
    if (next > VMM_REGION_END) return NULL;
    g_nextVirt = next;
    return (void*) base;
}

// Unmaps each page of the range and frees its physical frame; the
// virtual range is not reused yet.
void VMM_Free(void* base, uint64_t pages) {
    for (uint64_t i = 0; i < pages; i++) {
        void* phys;
        if (PTM_UnmapPage((uint8_t*) base + i * MEM_FRAME_SIZE, &phys)) PFA_FreePage(phys);
    }
    // the virtual range is not reused yet; a free list can come later
}

// Reserves a virtual range, backs each page with a zeroed physical frame
// and maps it with the given flags; on failure it unwinds and returns NULL.
void* VMM_Alloc(uint64_t pages, uint32_t flags) {
    uint8_t* base = ReserveRange(pages);
    if (base == NULL) return NULL;

    for (uint64_t i = 0; i < pages; i++) {
        void* phys = PFA_RequestPage();
        if (phys == NULL) { VMM_Free(base, i); return NULL; }
        MEM_Set(phys, 0, MEM_FRAME_SIZE);
        if (!PTM_Map(base + i * MEM_FRAME_SIZE, phys, flags)) {
            PFA_FreePage(phys);
            VMM_Free(base, i);
            return NULL;
        }
    }
    return base;
}

// Map a device's physical range uncached. Returns the pointer to the first byte.
void* VMM_MapMMIO(uint64_t phys, uint64_t bytes) {
    uint64_t offset = phys & (MEM_FRAME_SIZE - 1);
    uint64_t pages = (offset + bytes + MEM_FRAME_SIZE - 1) / MEM_FRAME_SIZE;
    uint8_t* base = ReserveRange(pages);
    if (base == NULL) return NULL;

    for (uint64_t i = 0; i < pages; i++) {
        if (!PTM_Map(base + i * MEM_FRAME_SIZE,
                     (void*)((phys & ~(uint64_t)(MEM_FRAME_SIZE - 1)) + i * MEM_FRAME_SIZE),
                     VMM_WRITE | VMM_NOCACHE)) return NULL;
    }
    return base + offset;
}
