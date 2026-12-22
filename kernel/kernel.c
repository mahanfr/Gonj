#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "apic/apic.h"
#include "boot/uefi_data.h"
#include "cpu/percpu.h"
#include "graphics/terminal.h"
#include "gdt/gdt.h"
#include "ipc/bootinfo.h"
#include "kernel_init.h"
#include "memory/heap.h"
#include "io/io.h"
#include "cpu/fpu.h"
#include "pci/acpi.h"
#include "sched/sched.h"
#include "sched/syscall.h"
#include "panic.h"
#include "paging/address_space.h"
#include "cpu/usermode.h"
#include "boot/bundle.h"
#include "ipc/ipc.h"
#include "ipc/hw.h"

extern uint64_t _KernelStart;
extern uint64_t _KernelEnd;

// Kernel entry point: brings up graphics, GDT/TSS, FPU, paging, heap,
// interrupts, APIC and ACPI, then unmasks the IRQs and idles forever.
void _start(UEFIBootData* uefiBootData) {
    Term_Graphics_Init(uefiBootData);

    GDTDescriptor gdtDescriptor;
    gdtDescriptor.limit = sizeof(GDT) - 1;
    gdtDescriptor.base = (uint64_t)&G_DefaultGDT;
    (void) LoadGDT(&gdtDescriptor);
    (void) GDT_InitTSS();
    print("Loaded the GDT and TSS Table\n");

    if (FPU_Init()) print("Initialized Floating Point Unit\n");
    else print("FXSR/SSE2 are not compatable with the CPU");

    (void) InitializeVirtMemory(uefiBootData);
    print("Initialized Virtual Memory\n");

    (void) MEM_InitializeHeap((void*) 0x0000100000000000, 0x10);
    print("Initialized Heap Memory\n");

    if (!AS_InitKernel()) Panic("AS_InitKernel failed");
    if (CPU_EnableSMEP()) print("SMEP enabled\n");

    (void) InitializeInterrupts();
    print("Initialized Interrupts\n");

    if (CPU_InitBSP() != NULL) print("Initialized per-CPU data (GS)\n");
    (void) Syscall_Init();
    (void) Sched_Init();

    if (APIC_Init(uefiBootData->rsdp)) print("Initialize APIC\n");
    else print("APIC init failed, staying on the PIC\n");

    (void) InitializeACPI(uefiBootData);
    print("Initialized ACPI\n");

    Hw_Init(uefiBootData);
    uint64_t ecam = 0;
    const MCFGHeader* mcfg = ACPI_FindTable(uefiBootData->rsdp, "MCFG");
    if (mcfg)
        ecam = ((const DeviceConfig*)((const uint8_t*) mcfg + sizeof(MCFGHeader)))->baseAddress;

    IO_OutByte(INT_PIC1_DATA, 0b11111000);
    IO_OutByte(INT_PIC2_DATA, 0b11101111);
    asm("sti");

    print("Kernel Initialized.\n");
    APIC_Sleep(1000);

    if (uefiBootData->bundleBase && Bundle_Init(uefiBootData->bundleBase, uefiBootData->bundleSize)) {
        const BundleEntry* init = Bundle_Find("init");
        if (init) {
            Process* p = Proc_SpawnElf(init->name, init->data, init->size, BOOTINFO_VA);
            if (p) {
                Ipc_GrantSpawner(p);
                Hw_GrantRoot(p);
                Boot_GrantInfo(p, uefiBootData, ecam);
            }
        }
        else print("no init in the boot bundle");
    } else print("no valid boot bundle");

    while (true) {
        Sched_Reap();
        Sched_Yield();
        asm ("hlt");
    }
}
