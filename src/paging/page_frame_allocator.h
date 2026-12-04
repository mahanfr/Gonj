#ifndef PAGE_FRAME_ALLOCATOR_HEADER
#define PAGE_FRAME_ALLOCATOR_HEADER

#include <stdbool.h>
#include "../common/uefi_memory.h"
#include <stdint.h>
#include <stddef.h>

bool  PFA_InitEfiMemoryMap(EFIMemoryDescriptor* mmap, size_t entries, size_t descSize);
void* PFA_RequestPage(void);
void* PFA_RequestContiguous(uint64_t count, uint64_t maxAddr);
void  PFA_LockPage(void* address);
void  PFA_LockPages(void* address, uint64_t pageCount);
void  PFA_LockRange(uint64_t address, uint64_t bytes);
void  PFA_FreePage(void* address);
void  PFA_FreePages(void* address, uint64_t pageCount);
uint64_t PFA_GetFreeMemorySize(void);
uint64_t PFA_GetUsedMemorySize(void);
uint64_t PFA_GetReservedMemorySize(void);

#endif
