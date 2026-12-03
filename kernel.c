#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "src/common/uefi_data.h"
#include "src/graphics/basic_graphics.h"
#include "src/gdt/gdt.h"
#include "src/kernel_init.h"
#include "src/memory/heap.h"
#include "src/io/io.h"

extern uint64_t _KernelStart;
extern uint64_t _KernelEnd;

static void DumpMemMap(const UEFIBootData* b, uint64_t maxAddr) {
    for (uint64_t i = 0; i < b->mMapEntries; i++) {
        const EFIMemoryDescriptor* d =
            (const EFIMemoryDescriptor*)((const uint8_t*) b->mMap + i * b->mMapDescSize);
        uint64_t s = (uint64_t) d->physAddr;
        if (s >= maxAddr) continue;
        print("%llX-%llX t%u\n", (unsigned long long) s,
              (unsigned long long)(s + d->numPages * 4096 - 1), d->type);
    }
}

void _start(UEFIBootData* uefiBootData) {
    (void) BG_Init(uefiBootData);
    BG_SetBgColor(0xFF181818);
    BG_ClearBg();
    DumpMemMap(uefiBootData, 0x1000000);   // everything below 16 MB
    print("%p\n", uefiBootData);
    print("%p\n", uefiBootData->rsdp);
    print("%p\n", uefiBootData->mMap);
    print("Hello World From Kernel!\n");

    GDTDescriptor gdtDescriptor;
    gdtDescriptor.limit = sizeof(GDT) - 1;
    gdtDescriptor.base = (uint64_t)&G_DefaultGDT;
    (void) LoadGDT(&gdtDescriptor);
    print("Loaded the GDT Table\n");

    (void) InitializeVirtMemory(uefiBootData);
    print("Initialized Virtual Memory\n");

    (void) MEM_InitializeHeap((void*) 0x0000100000000000, 0x10);
    print("Initialized Heap Memory\n");

    (void) InitializeInterrupts();
    print("Initialized Interrupts\n");

    (void) InitializeACPI(uefiBootData);
     print("Initialized ACPI\n");

    IO_OutByte(INT_PIC1_DATA, 0b11111000);
    IO_OutByte(INT_PIC2_DATA, 0b11101111);
    asm("sti");

    print("Kernel Initialized.\n");

    while(true) { asm ("hlt"); }
}
