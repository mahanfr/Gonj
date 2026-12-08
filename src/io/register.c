#include "register.h"

// The APIC timer is the only tick source after the PIC is disabled.
// Needs interrupts enabled.
void DelayMs(uint64_t ms) {
    if (APIC_IsEnabled()) APIC_Sleep(ms);
    else                  PIT_Sleep(ms);
}

// Waits up to timeoutMs for (reg & mask) == want.
bool WaitReg(volatile uint8_t* base, uint32_t off, uint32_t mask, uint32_t want, uint32_t timeoutMs) {
    for (uint32_t i = 0; i < timeoutMs; i++) {
        if ((Rd32(base, off) & mask) == want) return true;
        DelayMs(1);
    }
    return (Rd32(base, off) & mask) == want;
}
