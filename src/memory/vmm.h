#ifndef MEMORY_VMM_HEADER
#define MEMORY_VMM_HEADER

#include <stdint.h>

void  VMM_Free(void* base, uint64_t pages);
void* VMM_Alloc(uint64_t pages, uint32_t flags);
void* VMM_MapMMIO(uint64_t phys, uint64_t bytes);
 
#endif // !MEMORY_VMM_HEADER
