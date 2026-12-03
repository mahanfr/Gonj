#ifndef MEMORY_HEADER
#define MEMORY_HEADER

#include <stdint.h>
#include <stddef.h>
#include "common/uefi_memory.h"

#define MEM_FRAME_SIZE 0x1000

uint64_t MEM_GetTotalSize     (EFIMemoryDescriptor* mmap, uint64_t entries, uint64_t descSize);
uint64_t MEM_GetHighestAddress(EFIMemoryDescriptor* mmap, uint64_t entries, uint64_t descSize);

void MEM_Set  (void* start, uint8_t value, uint64_t bytes);
void MEM_Set32(void* start, uint32_t value, uint64_t bytes);
void MEM_Set64(void* start, uint64_t value, uint64_t bytes);
void MEM_Copy (void* dst, const void* src, uint64_t bytes);

void* memset (void* dst, int c, size_t n);
void* memcpy (void* dest, const void* src, size_t n);
void* memmove(void* dst, const void* src, size_t n);
int   memcmp (const void* a, const void* b, size_t n);

#endif
