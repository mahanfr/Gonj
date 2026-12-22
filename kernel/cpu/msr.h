#ifndef CPU_MSR_HEADER
#define CPU_MSR_HEADER

#include <stdint.h>

#define MSR_APIC_BASE      0x1B
#define MSR_X2APIC_BASE    0x800
#define MSR_FS_BASE        0xC0000100
#define MSR_GS_BASE        0xC0000101
#define MSR_KERNEL_GS_BASE 0xC0000102

static inline uint64_t MSR_Read(uint32_t msr) {
    uint32_t lo, hi;
    asm volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));
    return ((uint64_t) hi << 32) | lo;
}

static inline void MSR_Write(uint32_t msr, uint64_t value) {
    asm volatile("wrmsr" : : "a"((uint32_t) value), "d"((uint32_t)(value >> 32)), "c"(msr) : "memory");
}

#endif // !CPU_MSR_HEADER
