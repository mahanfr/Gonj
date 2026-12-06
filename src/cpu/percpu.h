#ifndef CPU_PERCPU_HEADER
#define CPU_PERCPU_HEADER

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CPU_MAX 64

typedef struct PerCpu PerCpu;
struct PerCpu {
    PerCpu*  self;
    uint32_t cpuId;
    uint32_t apicId;
    uint64_t kernelStack;
    uint64_t userRsp;
    uint64_t irqDepth;
    uint64_t ticks;
    void*    tss;
    void*    currentThread;
} __attribute__((aligned(64)));

_Static_assert(offsetof(PerCpu, self) == 0, "self pointer must be at gs:0");

// allocate slot 0 and load GS
PerCpu*  CPU_InitBSP(void);
// BSP: reserve a slot for an AP
PerCpu*  CPU_Allocate(uint32_t apicId);
// run ON the target CPU
void     CPU_LoadGS(PerCpu* cpu);
PerCpu*  CPU_Get(uint32_t cpuId);
uint32_t CPU_Count(void);

static inline PerCpu* CPU_Current(void) {
    PerCpu* p;
    asm volatile("movq %%gs:%c1, %0" : "=r"(p) : "i"(offsetof(PerCpu, self)));
    return p;
}

static inline uint32_t CPU_CurrentId(void) {
    uint32_t id;
    asm volatile("movl %%gs:%c1, %0" : "=r"(id) : "i"(offsetof(PerCpu, cpuId)));
    return id;
}

#endif // !CPU_PERCPU_HEADER
