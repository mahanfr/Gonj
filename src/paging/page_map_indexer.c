#include "page_map_indexer.h"

PageMapIndexer PMI_Create(uint64_t va) {
    PageMapIndexer p;
    va >>= 12;  p.PT_i   = va & 0x1ff;
    va >>=  9;  p.PD_i   = va & 0x1ff;
    va >>=  9;  p.PDP_i  = va & 0x1ff;
    va >>=  9;  p.PML4_i = va & 0x1ff;
    return p;
}
