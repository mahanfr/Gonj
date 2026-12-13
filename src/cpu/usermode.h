#ifndef CPU_USERMODE_HEADER
#define CPU_USERMODE_HEADER

#include <stdbool.h>
#include <stdint.h>

// Drops to ring 3 at rip with the given user stack. Interrupts are enabled in user mode.
void UserMode_Enter(uint64_t rip, uint64_t rsp) __attribute__((noreturn));

// Turns on SMEP when the CPU has it (the kernel must never execute user pages).
bool CPU_EnableSMEP(void);

#endif // !CPU_USERMODE_HEADER
