#include "isr.h"
#include <stddef.h>
#include <stdint.h>
#include "idt.h"
#include "interrupt_handler.h"
#include "interrupts.h"
#include "../apic/apic.h"
#include "../klog.h"
#include "../io/io.h"
#include "../panic.h"
#include "../interrupts/pit.h"
#include "../sched/sched.h"
#include "../sched/syscall.h"
#include "../userinput/keyboard.h"
#include "../ipc/hw.h"

// isr.s depends on this layout
_Static_assert(sizeof(TrapFrame)           == 688, "TrapFrame size (isr.s)");
_Static_assert(offsetof(TrapFrame, vector) == 632, "TrapFrame.vector (isr.s)");
_Static_assert(offsetof(TrapFrame, rip)    == 648, "TrapFrame.rip (isr.s)");
_Static_assert(offsetof(TrapFrame, cs)     == 656, "TrapFrame.cs (isr.s)");
_Static_assert(offsetof(TrapFrame, ss)     == 680, "TrapFrame.ss (isr.s)");

extern const uint64_t IsrStubTable[32];
extern const uint64_t IsrStubIrqTable[4];
extern const uint64_t IsrStubUserIrqTable[16];

static const char* const kExceptionNames[32] = {
    "Divide Error", "Debug", "NMI", "Breakpoint", "Overflow", "Bound Range Exceeded",
    "Invalid Opcode", "Device Not Available", "Double Fault", "Coprocessor Overrun",
    "Invalid TSS", "Segment Not Present", "Stack Fault", "General Protection Fault",
    "Page Fault", "Reserved", "x87 Floating-Point", "Alignment Check", "Machine Check",
    "SIMD Floating-Point", "Virtualization", "Control Protection", "Reserved", "Reserved",
    "Reserved", "Reserved", "Reserved", "Reserved", "Hypervisor Injection",
    "VMM Communication", "Security", "Reserved",
};

void ISR_Install(void) {
    for (int v = 0; v < 32; v++) INTH_SetInterruptHandler((uint8_t) v, IsrStubTable[v]);
    INTH_SetInterruptHandler(0x20,                 IsrStubIrqTable[0]);
    INTH_SetInterruptHandler(0x21,                 IsrStubIrqTable[1]);
    INTH_SetInterruptHandler(APIC_VECTOR_TIMER,    IsrStubIrqTable[2]);
    INTH_SetInterruptHandler(APIC_VECTOR_SPURIOUS, IsrStubIrqTable[3]);

    // double fault keeps its own stack
    INTH_SetIST(8, 1);
    // page faults run on the thread's kernel stack (they can kill a thread)
    INTH_SetIST(14, 0);

    for (int i=0; i < HW_IRQ_SLOTS; i++) {
        INTH_SetInterruptHandler((uint8_t)(HW_IRQ_VECTOR_BASE + i), IsrStubUserIrqTable[i]);
    }
}

bool ISR_IsInstalled(void) {
    IDTR idtr = IDT_GetInterruptTable();
    IDTDescEntry* table = (IDTDescEntry*) idtr.offset;
    for (int v = 0; v < 32; v++)
        if (IDT_GetOffset(&table[v]) != IsrStubTable[v]) return false;
    return IDT_GetOffset(&table[APIC_VECTOR_TIMER]) == IsrStubIrqTable[2] &&
           IDT_GetOffset(&table[0x20]) == IsrStubIrqTable[0] &&
           IDT_GetOffset(&table[0x21]) == IsrStubIrqTable[1];
}

static inline void IrqEoi(void) {
    if (APIC_IsEnabled()) APIC_EndOfInterrupt();
    else                  INT_PIC_EndMaster();
}

static void Exception(TrapFrame* tf) {
    uint64_t cr2 = 0;
    if (tf->vector == 14) asm volatile("mov %%cr2, %0" : "=r"(cr2));

    if (tf->cs & 3) {
        // A user program misbehaved: kill that thread, the kernel keeps running.
        Process* p = Proc_Current();
        Klog("%s:%u killed: %s at rip=%llX err=%llX cr2=%llX",
              p ? p->name : "?", p ? p->pid : 0u, kExceptionNames[tf->vector],
              (unsigned long long) tf->rip, (unsigned long long) tf->error,
              (unsigned long long) cr2);
        Thread_Exit();
    }
    PanicFault(kExceptionNames[tf->vector], (const InterruptFrame*) &tf->rip, tf->error, cr2);
}

void IsrDispatch(TrapFrame* tf) {
    if (tf->vector < 32) { Exception(tf); return; }

    if (tf->vector >= HW_IRQ_VECTOR_BASE && tf->vector < HW_IRQ_VECTOR_BASE + HW_IRQ_SLOTS) {
        Hw_IrqFire(tf->vector - HW_IRQ_VECTOR_BASE);
        return;
    }
    switch (tf->vector) {
        // pseudo vector built by SyscallEntry
        case 0x80:
            SyscallDispatch(tf);
            break;
        case 0x20:
            PIT_Tick();
            IrqEoi();
            break;
        case 0x21:
            UI_Handle_Keyboard(IO_InByte(0x60));
            IrqEoi();
            break;
        case APIC_VECTOR_TIMER:
            APIC_TimerTick();
            // EOI first: Sched_Tick may switch threads
            APIC_EndOfInterrupt();
            Sched_Tick(tf);
            break;
        default:
            // APIC spurious: no EOI
            break;
    }
}
