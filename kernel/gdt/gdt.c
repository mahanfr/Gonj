#include "gdt.h"
#include <stdint.h>
#include <stddef.h>

#define IST_STACK_SIZE 16384

_Static_assert(offsetof(GDT, kernelCode) == GDT_KERNEL_CS,        "kernel CS must be 0x08");
_Static_assert(offsetof(GDT, kernelData) == GDT_KERNEL_DS,        "kernel DS must be 0x10");
_Static_assert(offsetof(GDT, userData)   == (GDT_USER_DS & ~3),   "user DS must be 0x18");
_Static_assert(offsetof(GDT, userCode)   == (GDT_USER_CS & ~3),   "user CS must be 0x20");
_Static_assert(offsetof(GDT, tss)        == GDT_TSS_SELECTOR,     "TSS must be 0x28");

__attribute__((aligned(0x1000)))
GDT G_DefaultGDT = {
    {0x0000, 0x0000, 0x00, 0x00, 0x00, 0x00},
    {0x0000, 0x0000, 0x00, 0x9a, 0xA0, 0x00},
    {0x0000, 0x0000, 0x00, 0x92, 0xA0, 0x00},
    {0x0000, 0x0000, 0x00, 0xF2, 0xA0, 0x00},
    {0x0000, 0x0000, 0x00, 0xFA, 0xA0, 0x00},
    {0},
};

static TSS g_tss;
static uint8_t g_rsp0Stack[IST_STACK_SIZE] __attribute__((aligned(16)));
static uint8_t g_ist1Stack[IST_STACK_SIZE] __attribute__((aligned(16)));
static uint8_t g_ist2Stack[IST_STACK_SIZE] __attribute__((aligned(16)));

// Fills the TSS with the ring 0 and IST stack tops, encodes its address
// into the GDT descriptor and loads the task register.
void GDT_InitTSS(void) {
    g_tss.rsp0   = (uint64_t) (g_rsp0Stack + IST_STACK_SIZE);
    g_tss.ist[0] = (uint64_t) (g_ist1Stack + IST_STACK_SIZE);
    g_tss.ist[1] = (uint64_t) (g_ist2Stack + IST_STACK_SIZE);
    g_tss.iomap_base = sizeof(TSS);

    uint64_t base  = (uint64_t) &g_tss;
    uint32_t limit = sizeof(TSS) - 1;

    TSSDescriptor* d = &G_DefaultGDT.tss;
    d->limit_low        = (uint16_t)(limit & 0xFFFF);
    d->base_low         = (uint16_t)(base & 0xFFFF);
    d->base_mid         = (uint8_t)((base >> 16) & 0xFF);
    // present, type 9 = available 64-bit TSS
    d->access           = 0x89;
    d->limit_high_flags = (uint8_t)((limit >> 16) & 0x0F);
    d->base_high        = (uint8_t)((base >> 24) & 0xFF);
    d->base_upper       = (uint32_t)(base >> 32);
    d->reserved         = 0;

    uint16_t sel = GDT_TSS_SELECTOR;
    asm volatile("ltr %0" : : "r"(sel) : "memory");
}

void GDT_SetKernelStack(uint64_t top) {
    g_tss.rsp0 = top;
}
