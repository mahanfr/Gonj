#include "pit.h"
#include <stdint.h>
#include "../io/io.h"

#define PIT_CH0_DATA              0x40
#define PIT_COMMAND               0x43
#define PIT_CMD_CH0_LOHI_RATEGEN  0x34
#define PIT_MIN_DIVISOR           100u
#define PIT_MAX_DIVISOR           65536u
#define RFLAGS_IF                 (1ULL << 9)

static volatile uint64_t g_ticks   = 0;
static volatile uint64_t g_clocks  = 0;
static volatile uint32_t g_divisor = PIT_MAX_DIVISOR;

// Saves the current RFLAGS and disables interrupts, returning the flags.
static uint64_t SaveFlagsAndCli(void) {
    uint64_t flags;
    asm volatile("pushfq; popq %0; cli": "=r"(flags): : "memory");
    return flags;
}

// Re-enables interrupts if they were enabled in the saved RFLAGS.
static void RestoreFlags(uint64_t flags) {
    if (flags & RFLAGS_IF) asm volatile("sti" : : : "memory");
}

// Clamps the divisor, then programs PIT channel 0 for rate generation
// with interrupts disabled so the counter updates atomically.
void PIT_SetDivisor(uint32_t divisor) {
    if (divisor < PIT_MIN_DIVISOR) divisor = PIT_MIN_DIVISOR;
    if (divisor > PIT_MAX_DIVISOR) divisor = PIT_MAX_DIVISOR;

    uint16_t hw = (uint16_t) divisor;

    uint64_t flags = SaveFlagsAndCli();
    g_divisor = divisor;
    IO_OutByte(PIT_COMMAND, PIT_CMD_CH0_LOHI_RATEGEN);
    IO_OutByte(PIT_CH0_DATA, (uint8_t)(hw & 0xFF));
    IO_OutByte(PIT_CH0_DATA, (uint8_t)(hw >> 8));
    RestoreFlags(flags);
}

// Converts a frequency in Hz to the nearest PIT divisor.
void PIT_SetFrequency(uint32_t hz) {
    if (hz == 0) hz = 1;
    PIT_SetDivisor((uint32_t)((PIT_BASE_FREQUENCY + hz / 2) / hz));
}

uint32_t PIT_GetFrequency(void) {
    uint32_t div = g_divisor;
    return (uint32_t)((PIT_BASE_FREQUENCY + div / 2) / div);
}

// Advances the PIT clock and tick counters; called from the timer IRQ.
void PIT_Tick(void) {
    g_clocks += g_divisor;
    g_ticks++;
}

uint64_t PIT_GetTicks(void) {
    return g_ticks;
}

// Converts the accumulated PIT clocks to milliseconds.
uint64_t PIT_GetUptimeMs(void) {
    return g_clocks * 1000 / PIT_BASE_FREQUENCY;
}

// Busy-waits with hlt until the requested number of milliseconds has
// elapsed, restoring the caller's interrupt state afterwards.
void PIT_Sleep(uint64_t milliseconds) {
    uint64_t flags;
    asm volatile("pushfq; popq %0" : "=r"(flags) : : "memory");
    asm volatile("sti" : : : "memory");

    uint64_t target = g_clocks + (milliseconds * PIT_BASE_FREQUENCY + 999) / 1000 + g_divisor;
    while (g_clocks < target) {
        asm volatile("hlt");
    }

    if (!(flags & RFLAGS_IF)) asm volatile("cli" : : : "memory");
}
