#include "interrupts.h"
#include <stdbool.h>
#include <stdint.h>
#include "../panic.h"
#include "../io/io.h"
#include "../userinput/keyboard.h"
#include "../scheduling/pit.h"
#include "../apic/apic.h"
#include "../cpu/percpu.h"

// Signals end-of-interrupt to the LAPIC when it is active, otherwise to
// the master PIC.
static inline void IRQ_EOI(void) {
    if (APIC_IsEnabled()) APIC_EndOfInterrupt();
    else                  INT_PIC_EndMaster();
}

// Puts the PIC into OCW3 in-service-read mode and returns its ISR.
static uint8_t PIC_ReadISR(uint16_t cmdPort) {
    // OCW3: read In-Service Register
    IO_OutByte(cmdPort, 0x0B);
    return IO_InByte(cmdPort);
}

static inline uint64_t ReadCR2(void) {
    uint64_t v;
    asm volatile("mov %%cr2, %0" : "=r"(v));
    return v;
}

// Handles IRQ7: a real interrupt is acknowledged, a spurious one is
// ignored without an EOI.
// IRQ7
__attribute__((interrupt)) void INT_SpuriousMaster(InterruptFrame* frame) {
    (void) frame;
    if (PIC_ReadISR(INT_PIC1_COMMAND) & 0x80) {
        // real IRQ7 -> EOI
        INT_PIC_EndMaster();
    }
    // spurious -> no EOI
}

// Handles IRQ15: a real interrupt is acknowledged on both PICs, a
// spurious one only on the master.
// IRQ15
__attribute__((interrupt)) void INT_SpuriousSlave(InterruptFrame* frame) {
    (void) frame;
    if (PIC_ReadISR(INT_PIC2_COMMAND) & 0x80) {
        // real IRQ15 -> EOI both
        INT_PIC_EndSlave();
    } else {
        // spurious -> only master gets EOI
        INT_PIC_EndMaster();
    }
}

// Panics on a CPU exception that has no dedicated handler.
__attribute__((interrupt)) void INT_UnhandledException(InterruptFrame* frame) {
    PanicFault("Unhandled CPU exception", frame, 0, 0);
}

// Panics on a CPU exception that pushes an error code.
__attribute__((interrupt)) void INT_UnhandledExceptionErr(InterruptFrame* frame, uint64_t err) {
    PanicFault("Unhandled CPU exception (with error code)", frame, err, 0);
}

// Panics on a page fault after reading the faulting address from CR2.
__attribute__((interrupt)) void INT_PageFaultHandler(InterruptFrame* frame, uint64_t err) {
    PanicFault("Page Fault", frame, err, ReadCR2());
}

// Panics on a double fault.
__attribute__((interrupt)) void INT_DoubleFaultHandler(InterruptFrame* frame, uint64_t err) {
    PanicFault("Double Fault", frame, err, 0);
}

// Panics on a general protection fault.
__attribute__((interrupt)) void INT_GPFaultHandler(InterruptFrame* frame, uint64_t err) {
    PanicFault("General Protection Fault", frame, err, 0);
}

// Reads the scancode from port 0x60, feeds it to the keyboard driver,
// then acknowledges the interrupt.
__attribute__((interrupt)) void INT_KeyboardIntHandler(InterruptFrame* frame) {
    (void) frame;
    UI_Handle_Keyboard(IO_InByte(0x60));
    IRQ_EOI();
}

// Advances the PIT tick counters and acknowledges the timer IRQ.
__attribute__((interrupt)) void INT_PIT_Handler(InterruptFrame* frame) {
    (void) frame;
    PIT_Tick();
    IRQ_EOI();
}


// Advances the APIC timer ticks and signals end-of-interrupt to the LAPIC.
__attribute__((interrupt)) void INT_ApicTimerHandler(InterruptFrame* frame) {
    (void) frame;
    APIC_TimerTick();
    APIC_EndOfInterrupt();
}

// Ignores a spurious APIC interrupt; the LAPIC needs no EOI here.
__attribute__((interrupt)) void INT_ApicSpuriousHandler(InterruptFrame* frame) {
    (void) frame;
}

// Masks every line on both PICs.
void INT_PIC_Disable(void) {
    IO_OutByte(INT_PIC1_DATA, 0xFF);
    IO_OutByte(INT_PIC2_DATA, 0xFF);
}

// Sends an end-of-interrupt to the master PIC.
void INT_PIC_EndMaster(void){
    IO_OutByte(INT_PIC1_COMMAND, INT_PIC_EOI);
}

// Sends an end-of-interrupt to the slave PIC, then to the master.
void INT_PIC_EndSlave(void){
    IO_OutByte(INT_PIC2_COMMAND, INT_PIC_EOI);
    IO_OutByte(INT_PIC1_COMMAND, INT_PIC_EOI);
}

// Reprograms both PICs with the ICW sequence so their IRQs arrive on the
// given vector offsets, restoring the saved masks afterwards.
void INT_PIC_Remap(uint32_t offset1, uint32_t offset2) {
    uint8_t a1,a2;
    a1 = IO_InByte(INT_PIC1_DATA);
    IO_Wait();
    a2 = IO_InByte(INT_PIC2_DATA);
    IO_Wait();

    IO_OutByte(INT_PIC1_COMMAND, INT_ICW1_INIT | INT_ICW1_ICW4);
    IO_Wait();
    IO_OutByte(INT_PIC2_COMMAND, INT_ICW1_INIT | INT_ICW1_ICW4);
    IO_Wait();
    IO_OutByte(INT_PIC1_DATA, offset1);
    IO_Wait();
    IO_OutByte(INT_PIC2_DATA, offset2);
    IO_Wait();
    IO_OutByte(INT_PIC1_DATA, 4);
    IO_Wait();
    IO_OutByte(INT_PIC2_DATA, 2);
    IO_Wait();
    IO_OutByte(INT_PIC1_DATA, INT_ICW4_8086);
    IO_Wait();
    IO_OutByte(INT_PIC2_DATA, INT_ICW4_8086);
    IO_Wait();
    IO_OutByte(INT_PIC1_DATA, a1);
    IO_Wait();
    IO_OutByte(INT_PIC2_DATA, a2);
}
