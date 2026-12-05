#include "fpu.h"
#include <stdint.h>

#define CR0_MP         (1ULL << 1)    // monitor coprocessor
#define CR0_EM         (1ULL << 2)    // x87 emulation: must be 0
#define CR0_TS         (1ULL << 3)    // task switched: must be 0 (until you do lazy switching)
#define CR0_NE         (1ULL << 5)    // native x87 error reporting
#define CR4_OSFXSR     (1ULL << 9)    // OS supports FXSAVE/FXRSTOR and SSE
#define CR4_OSXMMEXCPT (1ULL << 10)   // OS handles SSE exceptions (#XM)

static void Cpuid(uint32_t leaf, uint32_t* a, uint32_t* b, uint32_t* c, uint32_t* d) {
    asm volatile ("cpuid": "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d) : "a"(leaf), "c"(0));
}

// Checks CPUID for x87, FXSR, SSE and SSE2, enables them in CR0/CR4,
// and initializes the x87 unit and MXCSR.
bool FPU_Init(void) {
    uint32_t a, b, c, d;
    Cpuid(1, &a, &b, &c, &d);

    const uint32_t needEdx = (1u << 0)   // x87 FPU
                           | (1u << 24)  // FXSAVE/FXRSTOR
                           | (1u << 25)  // SSE
                           | (1u << 26); // SSE2
    if ((d & needEdx) != needEdx) return false;
    uint64_t cr0, cr4;
    asm volatile("mov %%cr0, %0" : "=r"(cr0));
    cr0 &= ~(CR0_EM | CR0_TS);
    cr0 |=  (CR0_MP | CR0_NE);
    asm volatile("mov %0, %%cr0" : : "r"(cr0) : "memory");

    asm volatile("mov %%cr4, %0" : "=r"(cr4));
    cr4 |= CR4_OSFXSR | CR4_OSXMMEXCPT;
    asm volatile("mov %0, %%cr4" : : "r"(cr4) : "memory");

    asm volatile("fninit");
    uint32_t mxcsr = 0x1F80;
    asm volatile("ldmxcsr %0" : : "m"(mxcsr));
    return true;
}
