#include "kstack.h"
#include <stddef.h>
#include "../memory.h"
#include "../paging/page_frame_allocator.h"
#include "../paging/page_table_manager.h"

void* KStack_Create(uint64_t virtBase, uint64_t pages) {
    uint64_t first = virtBase + MEM_FRAME_SIZE;

    for (uint64_t i = 0; i < pages; i++) {
        void* phys = PFA_RequestPage();
        if (phys == NULL) return NULL;
        if (!PTM_MapMemory((void*)(first + i * MEM_FRAME_SIZE), phys)) return NULL;
    }

    MEM_Set((void*) first, 0, pages * MEM_FRAME_SIZE);
    return (void*)(first + pages * MEM_FRAME_SIZE);
}
