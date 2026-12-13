#include "usermode.h"
#include <stdint.h>

#define CR4_SMEP (1ULL << 20)

bool CPU_EnableSMEP(void) {
    uint32_t a, b, c, d;
    asm volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(0), "c"(0));
    if (a < 7) return false;
    asm volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(7), "c"(0));
    if (!(b & (1u << 7))) return false;

    uint64_t cr4;
    asm volatile("mov %%cr4, %0" : "=r"(cr4));
    cr4 |= CR4_SMEP;
    asm volatile("mov %0, %%cr4" : : "r"(cr4) : "memory");
    return true;
}
