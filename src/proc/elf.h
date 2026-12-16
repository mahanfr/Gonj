#ifndef PROC_ELF_HEADER
#define PROC_ELF_HEADER

#include <stdint.h>
#include "../paging/address_space.h"

// Loads the PT_LOAD segments of a static x86-64 ELF executable into `as`:
//   - every segment must lie in the user image range and be page aligned in memory
//   - segments are W^X (a segment that asks for both is refused)
//   - the entry point must be inside an executable segment
// Returns NULL on success (and sets *entry) or a static error string. On failure the caller
// destroys the address space, which frees whatever was mapped so far.
const char* ELF_Load(AddressSpace* as, const void* image, uint64_t size, uint64_t* entry);

#endif // !PROC_ELF_HEADER
