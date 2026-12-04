#include "kernel_init.h"
#include "interrupts/interrupt_handler.h"
#include "interrupts/interrupts.h"
#include "io/io.h"
#include "paging/page_frame_allocator.h"
#include "paging/paging.h"
#include "paging/page_table_manager.h"
#include "memory.h"
#include "pci/acpi.h"
#include "pci/pci.h"
#include "graphics/basic_graphics.h"
#include "panic.h"
#include <stdint.h>

extern uint64_t _KernelStart;
extern uint64_t _KernelEnd;

static uint64_t AlignDown(uint64_t v, uint64_t a) { return v & ~(a - 1); }
static uint64_t AlignUp(uint64_t v, uint64_t a)   { return (v + a - 1) & ~(a - 1); }
static void MapOrPanic(uint64_t virt, uint64_t phys) {
    if (!PTM_MapMemory((void*) virt, (void*) phys)) {
        Panic("Out of memory while building the page tables");
    }
}

void InitializeVirtMemory(UEFIBootData* uefiBootData) {
    // Init PageFrame Memory Mapping
    if (!PFA_InitEfiMemoryMap(uefiBootData->mMap, uefiBootData->mMapEntries, uefiBootData->mMapDescSize)) {
        Panic("Page frame allocator init failed (no room for the bitmap)");
    }

    // Locking Kernels location in memory
    // uint64_t kernelSize = (uint64_t)&_KernelEnd - (uint64_t)&_KernelStart;
    // uint64_t kernelPages = (uint64_t)(kernelSize / MEM_FRAME_SIZE) + 1;
    // PFA_LockPages(&_KernelStart, kernelPages);
    // PFA_LockPages(uefiBootData->frameBuffer->baseAddress,
    //         uefiBootData->frameBuffer->bufferSize / MEM_FRAME_SIZE + 1);
    PFA_LockRange((uint64_t) &_KernelStart, (uint64_t) &_KernelEnd - (uint64_t) &_KernelStart);
    PFA_LockRange((uint64_t) uefiBootData->frameBuffer->baseAddress, uefiBootData->frameBuffer->bufferSize);


    // Create a PageTableManager
    PageTable* pml4 = (PageTable*) PFA_RequestPage();
    // MEM_Set64(PML4, 0, MEM_FRAME_SIZE);
    // (void) PTM_Create(PML4);
    if (pml4 == NULL) Panic("No memory for PML4");
    MEM_Set(pml4, 0, MEM_FRAME_SIZE);
    PTM_Create(pml4);

    // Map All the Pages of Memory to thire Virtual Memory
    // uint64_t memorySize = MEM_GetTotalSize(uefiBootData->mMap,
    //         uefiBootData->mMapEntries, uefiBootData->mMapDescSize);
    // for(uint64_t i = 0; i < memorySize; i+= MEM_FRAME_SIZE) {
    //     PTM_MapMemory((void*)i, (void*)i);
    // }
    uint64_t top = AlignUp(
        MEM_GetHighestAddress(uefiBootData->mMap, uefiBootData->mMapEntries, uefiBootData->mMapDescSize),
        PTM_LARGE_PAGE_SIZE);

    for (uint64_t a = MEM_FRAME_SIZE; a < PTM_LARGE_PAGE_SIZE; a += MEM_FRAME_SIZE) {
        MapOrPanic(a, a);
    }
    for (uint64_t a = PTM_LARGE_PAGE_SIZE; a < top; a += PTM_LARGE_PAGE_SIZE) {
        if (!PTM_MapLargePage((void*) a, (void*) a)) Panic("Failed to map RAM");
    }
    // Map All the Pages of Memory to thire Virtual Memory
    // for(uint64_t i = (uint64_t) uefiBootData->frameBuffer->baseAddress;
    //         i < (uint64_t)uefiBootData->frameBuffer->baseAddress + uefiBootData->frameBuffer->bufferSize;
    //         i+= MEM_FRAME_SIZE) {
    //     PTM_MapMemory((void*)i, (void*)i);
    // }
    uint64_t fbStart = AlignDown((uint64_t) uefiBootData->frameBuffer->baseAddress, MEM_FRAME_SIZE);
    uint64_t fbEnd = AlignUp((uint64_t) uefiBootData->frameBuffer->baseAddress +
                             uefiBootData->frameBuffer->bufferSize, MEM_FRAME_SIZE);
    for (uint64_t a = fbStart; a < fbEnd; a += MEM_FRAME_SIZE) {
        MapOrPanic(a, a);
    }

    uint32_t a, b, c, d;
    asm volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(0x80000001), "c"(0));
    if (d & (1u << 20)) {
        uint32_t lo, hi;
        asm volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(0xC0000080));
        lo |= (1u << 11);
        asm volatile("wrmsr" : : "a"(lo), "d"(hi),  "c"(0xC0000080));
    }

    asm("mov %0, %%cr3" :: "r" (pml4): "memory");
}

void InitializeInterrupts(void) {
    IDT_InitInterruptTable();

    for (int v = 0; v < 32; v++)
        INTH_SetInterruptHandler((uint8_t) v, (uint64_t) INT_UnhandledException);

    static const uint8_t errVectors[] = {8, 10, 11, 12, 13, 14, 17, 21, 29, 30};
    for (int i = 0; i < sizeof(errVectors); i++)
        INTH_SetInterruptHandler(errVectors[i], (uint64_t) INT_UnhandledExceptionErr);

    INTH_SetInterruptHandler(0x27, (uint64_t) INT_SpuriousMaster);
    INTH_SetInterruptHandler(0x2F, (uint64_t) INT_SpuriousSlave);

    INTH_SetInterruptHandler(0xE,  (uint64_t) INT_PageFaultHandler);
    INTH_SetInterruptHandler(0x8,  (uint64_t) INT_DoubleFaultHandler);
    INTH_SetInterruptHandler(0xD,  (uint64_t) INT_GPFaultHandler);
    INTH_SetInterruptHandler(0x20, (uint64_t) INT_PIT_Handler);
    INTH_SetInterruptHandler(0x21, (uint64_t) INT_KeyboardIntHandler);

    INTH_SetIST(8 , 1);
    INTH_SetIST(14, 2);

    IDTR idtr = IDT_GetInterruptTable();
    asm volatile("lidt %0" :: "m" (idtr));

    INT_PIC_Remap(0x20, 0x28);
    // unmask IRQ0 + IRQ1 only
    IO_OutByte(INT_PIC1_DATA, 0xFC);
    IO_OutByte(INT_PIC2_DATA, 0xFF);
    PIT_SetDivisor(2000);
    asm volatile("sti");
}

void InitializeACPI(UEFIBootData* uefiBootData) {
    if (!ACPI_ValidateRSDP(uefiBootData->rsdp)) {
        print("ACPI: Invalid RSDP\n");
        return;
    }
    MCFGHeader* mcfg = (MCFGHeader*) ACPI_FindTable(uefiBootData->rsdp, "MCFG");
    if (mcfg == NULL) {
        print("ACPI: MCFG table not found\n");
        return;
    }
    PCI_EnumeratePCI(mcfg);
}
