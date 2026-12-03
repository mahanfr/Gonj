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

static uint64_t SaveFlagsAndCli(void) {
    uint64_t flags;
    asm volatile("pushfq; popq %0; cli": "=r"(flags): : "memory");
    return flags;
}

static void RestoreFlags(uint64_t flags) {
    if (flags & RFLAGS_IF) asm volatile("sti" : : : "memory");
}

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

void PIT_SetFrequency(uint32_t hz) {
    if (hz == 0) hz = 1;
    PIT_SetDivisor((uint32_t)((PIT_BASE_FREQUENCY + hz / 2) / hz));
}

uint32_t PIT_GetFrequency(void) {
    uint32_t div = g_divisor;
    return (uint32_t)((PIT_BASE_FREQUENCY + div / 2) / div);
}

void PIT_Tick(void) {
    g_clocks += g_divisor;
    g_ticks++;
}

uint64_t PIT_GetTicks(void) {
    return g_ticks;
}

uint64_t PIT_GetUptimeMs(void) {
    return g_clocks * 1000 / PIT_BASE_FREQUENCY;
}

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
