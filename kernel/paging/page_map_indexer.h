#ifndef PAGE_MAP_INDEXER_HEADER
#define PAGE_MAP_INDEXER_HEADER

#include <stdint.h>

typedef struct {
    uint64_t PML4_i; // Page Map Level 4
    uint64_t  PDP_i; // Page Directory Pointer
    uint64_t   PD_i; // Page Directory Entry
    uint64_t   PT_i; // Page Table Entry
} PageMapIndexer;

PageMapIndexer PMI_Create(uint64_t virtualAddress);

#endif
