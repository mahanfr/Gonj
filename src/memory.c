#include "memory.h"
#include <stdint.h>
#include <stdbool.h>
#include "common/uefi_memory.h"

// Returns whether an EFI memory type counts as usable RAM.
static bool IsRamType(uint32_t type) {
    return (type >= 1 && type <= 10) || type == 14;
}

// Returns the memory map descriptor at index i.
static const EFIMemoryDescriptor* DescAt(EFIMemoryDescriptor* mmap, uint64_t i, uint64_t descSize) {
    return (const EFIMemoryDescriptor*) ((const uint8_t*) mmap + i * descSize);
}

// Sums the usable RAM regions of the memory map and returns the total
// size in bytes.
uint64_t MEM_GetTotalSize(EFIMemoryDescriptor* mmap, uint64_t entries, uint64_t descSize) {
    uint64_t pages = 0;
    for (uint64_t i=0; i < entries; i++) {
        const EFIMemoryDescriptor* d = DescAt(mmap, i, descSize);
        if (IsRamType(d->type)) pages += d->numPages;
    }
    return pages * MEM_FRAME_SIZE;
}

// Returns the highest physical address used by any usable RAM region.
uint64_t MEM_GetHighestAddress(EFIMemoryDescriptor *mmap, uint64_t entries, uint64_t descSize) {
    uint64_t top = 0;
    for (uint64_t i = 0; i < entries; i++) {
        const EFIMemoryDescriptor* d = DescAt(mmap, i, descSize);
        if (!IsRamType(d->type)) continue;
        uint64_t end = (uint64_t) d->physAddr + d->numPages * MEM_FRAME_SIZE;
        if (end > top) top = end;
    }
    return top;
}

// Fills memory with a 64-bit value using rep stosq, then fills any
// trailing bytes that do not form a full qword.
void MEM_Set64(void* dst, uint64_t value, uint64_t bytes) {
    uint64_t count = bytes >> 3;
    asm volatile("rep stosq" : "+D"(dst), "+c"(count) : "a"(value) : "memory");
    MEM_Set(dst, (uint8_t) value, bytes & 7);
}

// Fills memory with a 32-bit value using rep stosl, then fills the
// remaining bytes.
void MEM_Set32(void* dst, uint32_t value, uint64_t bytes) {
    uint64_t count = bytes >> 2;
    asm volatile("rep stosl" : "+D"(dst), "+c"(count) : "a"(value) : "memory");
    MEM_Set(dst, (uint8_t) value, bytes & 3);
}

// Fills memory with one byte value using rep stosb.
void MEM_Set(void* dst, uint8_t value, uint64_t bytes) {
    asm volatile("rep stosb" : "+D"(dst), "+c"(bytes) : "a"(value) : "memory");
}

void MEM_Copy(void* dst, const void* src, uint64_t bytes) {
    memcpy(dst, src, bytes);
}

// libc-style memset: fills n bytes with c and returns the destination.
void* memset(void* dst, int c, size_t n) {
    void* ret = dst;
    MEM_Set(dst, (uint8_t) c, n);
    return ret;
}

// libc-style memcpy: copies n bytes forward and returns the destination.
void* memcpy(void* restrict dst, const void* restrict src, size_t n) {
    void* ret = dst;
    asm volatile("rep movsb" : "+D"(dst), "+S"(src), "+c"(n) : : "memory");
    return ret;
}

// libc-style memmove: adjusts the copy direction so overlapping source
// and destination ranges are copied correctly.
void* memmove(void* dst, const void* src, size_t n) {
    uint8_t* d = (uint8_t*) dst;
    const uint8_t* s = (const uint8_t*) src;
    if (d == s || n == 0) return dst;

    if (d < s || d >= s + n) {
        asm volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n) : : "memory");
    } else {
        d += n - 1;
        s += n - 1;
        asm volatile("pushfq; cli; std; rep movsb; popfq"
                     : "+D"(d), "+S"(s), "+c"(n) : : "memory", "cc");
    }
    return dst;
}

// libc-style memcmp: returns the difference of the first differing byte
// pair, or zero when the buffers are equal.
int memcmp(const void* a, const void* b, size_t n) {
    const uint8_t* p = (const uint8_t*) a;
    const uint8_t* q = (const uint8_t*) b;
    for (size_t i = 0; i < n; i++) {
        if (p[i] != q[i]) return (int) p[i] - (int) q[i];
    }
    return 0;
}
