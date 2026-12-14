#ifndef INTERRUPTS_ISR_HEADER
#define INTERRUPTS_ISR_HEADER

#include "trapframe.h"

// Points exceptions 0-31 and the PIT/keyboard/APIC-timer/spurious vectors at the asm stubs.
// Call after the existing INTH_SetInterruptHandler calls (it overrides them) and before lidt.
void ISR_Install(void);

// Called by isr.s with the saved frame.
void IsrDispatch(TrapFrame* tf);

#endif // !INTERRUPTS_ISR_HEADER
