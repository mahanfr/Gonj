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

extern uint64_t _KernelStart;
extern uint64_t _KernelEnd;

void InitializeVirtMemory(UEFIBootData* uefiBootData) {
    // Init PageFrame Memory Mapping
    (void) PFA_InitEfiMemoryMap(
            uefiBootData->mMap,
            uefiBootData->mMapEntries,
            uefiBootData->mMapDescSize);

    // Locking Kernels location in memory
    uint64_t kernelSize = (uint64_t)&_KernelEnd - (uint64_t)&_KernelStart;
    uint64_t kernelPages = (uint64_t)(kernelSize / MEM_FRAME_SIZE) + 1;
    PFA_LockPages(&_KernelStart, kernelPages);
    PFA_LockPages(uefiBootData->frameBuffer->baseAddress,
            uefiBootData->frameBuffer->bufferSize / MEM_FRAME_SIZE + 1);

    // Create a PageTableManager
    PageTable* PML4 = (PageTable*) PFA_RequestPage();
    MEM_Set64(PML4, 0, MEM_FRAME_SIZE);
    (void) PTM_Create(PML4);

    // Map All the Pages of Memory to thire Virtual Memory
    uint64_t memorySize = MEM_GetTotalSize(uefiBootData->mMap,
            uefiBootData->mMapEntries, uefiBootData->mMapDescSize);
    for(uint64_t i = 0; i < memorySize; i+= MEM_FRAME_SIZE) {
        PTM_MapMemory((void*)i, (void*)i);
    }
    // Map All the Pages of Memory to thire Virtual Memory
    for(uint64_t i = (uint64_t) uefiBootData->frameBuffer->baseAddress;
            i < (uint64_t)uefiBootData->frameBuffer->baseAddress + uefiBootData->frameBuffer->bufferSize;
            i+= MEM_FRAME_SIZE) {
        PTM_MapMemory((void*)i, (void*)i);
    }

    asm("mov %0, %%cr3" :: "r" (PML4));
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
    SDTHeader* xsdt = (SDTHeader*)(uefiBootData->rsdp->XSDTAddress);
    MCFGHeader* mcfg = (MCFGHeader*) ACPI_FindTable(xsdt, (char*) "MCFG");

    PCI_EnumeratePCI(mcfg);
}
