#ifndef HIVE_COMPAT_MEMORY_H
#define HIVE_COMPAT_MEMORY_H
// Lets the kernel's block/FAT/exFAT/VFS sources build unchanged in user space.
#include "gonj.h"

#define MEM_FRAME_SIZE 0x1000
static inline void MEM_Set(void* d, uint8_t v, uint64_t n)        { memset(d, v, (size_t) n); }
static inline void MEM_Copy(void* d, const void* s, uint64_t n)   { memcpy(d, s, (size_t) n); }

#endif
