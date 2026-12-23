#ifndef PROC_ELF_HEADER
#define PROC_ELF_HEADER

#include <stdint.h>

// Creates a process from a static ELF64 image held in memory and starts it.
// caps[] show up in the child as handles 0..ncaps-1.
// Returns a process handle (>= 0), or a negative error with *why set.
int64_t elf_spawn_block(int spawner, const char* name, const void* image, uint64_t size,
                        const void* block, uint64_t blockSize, uint64_t blockVa,
                        uint64_t arg, const uint32_t* caps, uint64_t ncaps, const char** why);

int64_t elf_spawn(int spawner, const char* name, const void* image, uint64_t size,
                  uint64_t arg, const uint32_t* caps, uint64_t ncaps, const char** why);

#endif // !PROC_ELF_HEADER
