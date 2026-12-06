#include "percpu.h"
#include "msr.h"
#include "../memory.h"
#include <stdint.h>

static PerCpu   g_cpus[CPU_MAX];
static uint32_t g_cpuCount;

// Reserves and initializes the next free per-CPU slot.
PerCpu* CPU_Allocate(uint32_t apicId) {
    if (g_cpuCount >= CPU_MAX) return NULL;
    uint32_t id = g_cpuCount++;
    PerCpu *cpu = &g_cpus[id];
    MEM_Set(cpu, 0, sizeof(PerCpu));
    cpu->self = cpu;
    cpu->cpuId = id;
    cpu->apicId = apicId;
    return cpu;
}

// Points GS at this CPU's struct. Must run on the CPU that will use it.
// KERNEL_GS_BASE holds the *user* GS value for swapgs; 0 until user mode exists.
void CPU_LoadGS(PerCpu* cpu) {
    MSR_Write(MSR_GS_BASE, (uint64_t) cpu);
    MSR_Write(MSR_KERNEL_GS_BASE, 0);
}

PerCpu* CPU_InitBSP(void) {
    PerCpu* cpu = CPU_Allocate(0);
    if (cpu) CPU_LoadGS(cpu);
    return cpu;
}

PerCpu* CPU_Get(uint32_t id) { return id < g_cpuCount ? &g_cpus[id] : NULL; }
uint32_t CPU_Count(void)     { return g_cpuCount; }
