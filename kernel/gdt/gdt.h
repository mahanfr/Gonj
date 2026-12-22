#ifndef GDT_HEADER
#define GDT_HEADER

#include <stdint.h>

typedef struct {
    uint32_t reserved0;
    uint64_t rsp0;
    uint64_t rsp1;
    uint64_t rsp2;
    uint64_t reserved1;
    uint64_t ist[7];
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t iomap_base;
} __attribute__((packed)) TSS;

typedef struct {
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t  base_mid;
    uint8_t  access;
    uint8_t  limit_high_flags;
    uint8_t  base_high;
    uint32_t base_upper;
    uint32_t reserved;
} __attribute__((packed)) TSSDescriptor;

typedef struct {
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t base_middle;
    uint8_t access;
    uint8_t granularity;
    uint8_t base_high;
} __attribute__((packed)) GDTEntry;

typedef struct {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed)) GDTDescriptor;

typedef struct {
    GDTEntry null;
    GDTEntry kernelCode; // 0x08
    GDTEntry kernelData; // 0x10
    GDTEntry userData;   // 0x18
    GDTEntry userCode;   // 0x20
    TSSDescriptor tss;   // 0x28
} __attribute__((packed)) GDT
__attribute__((aligned(0x1000)));

#define GDT_KERNEL_CS    0x08
#define GDT_KERNEL_DS    0x10
#define GDT_TSS_SELECTOR 0x28
#define GDT_USER_DS      (0x18 | 3)
#define GDT_USER_CS      (0x20 | 3)

extern GDT G_DefaultGDT;
extern void LoadGDT(GDTDescriptor* gdtDescriptor);
void GDT_InitTSS(void);
// Stack the CPU switches to on a ring 3 -> ring 0 interrupt (per running thread).
void GDT_SetKernelStack(uint64_t top);

#endif // !GDT_HEADER
