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

void _start(UEFIBootData* uefiBootData) {
    (void) BG_Init(uefiBootData);
    BG_SetBgColor(0xFF181818);
    BG_ClearBg();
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
