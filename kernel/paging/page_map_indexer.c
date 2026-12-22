#include "page_map_indexer.h"

// Splits a virtual address into its PML4, PDP, PD and PT table indices.
PageMapIndexer PMI_Create(uint64_t va) {
    PageMapIndexer ix;
    va >>= 12;
    ix.PT_i   = va & 0x1FF; va >>= 9;
    ix.PD_i   = va & 0x1FF; va >>= 9;
    ix.PDP_i  = va & 0x1FF; va >>= 9;
    ix.PML4_i = va & 0x1FF;
    return ix;
}
