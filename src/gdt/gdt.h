#ifndef GDT_HEADER
#define GDT_HEADER

#include <stdint.h>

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
} __attribute__((packed)) GDTPtr;

typedef struct {
    GDTEntry null;
    GDTEntry kernelCode;
    GDTEntry kernelData;
    GDTEntry userNull;
    GDTEntry userCode;
    GDTEntry userData;
} __attribute__((packed)) GDT
__attribute__((aligned(0x1000)));

extern GDT G_DefaultGDT;
extern void LoadGDT(GDTPtr* gdtDescriptor);

#endif // !GDT_HEADER
