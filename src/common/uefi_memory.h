#ifndef UEFI_MEMORY_HEADER
#define UEFI_MEMORY_HEADER

#include <stdint.h>

const char* UEFI_MEM_TypeName(uint32_t type);

typedef struct {
    uint32_t type;
    uint32_t pad;
    void* physAddr;
    void* virtAddr;
    uint64_t numPages;
    uint64_t attribs;
} EFIMemoryDescriptor;

#endif

