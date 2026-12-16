#ifndef INTERRUPTS_ISR_HEADER
#define INTERRUPTS_ISR_HEADER

#include <stdbool.h>
#include "trapframe.h"

// Points exceptions 0-31 and the PIT/keyboard/APIC-timer/spurious vectors at the asm stubs.
// Call after the existing INTH_SetInterruptHandler calls (it overrides them) and before lidt.
void ISR_Install(void);

// True if the IDT entries for the APIC timer and syscall-path vectors still point at our stubs
// (an older INTH_SetInterruptHandler call made after ISR_Install() would silently undo it).
bool ISR_IsInstalled(void);

// Called by isr.s with the saved frame.
void IsrDispatch(TrapFrame* tf);

#endif // !INTERRUPTS_ISR_HEADER
