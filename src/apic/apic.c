#include "apic.h"
#include "ioapic.h"
#include <stddef.h>
#include <stdint.h>
#include "../cpu/msr.h"
#include "../interrupts/interrupts.h"
#include "../io/io.h"
#include "../memory/vmm.h"
#include "../pci/madt.h"
#include "../scheduling/pit.h"

#define LAPIC_ID          0x020
#define LAPIC_TPR         0x080
#define LAPIC_EOI         0x0B0
#define LAPIC_SVR         0x0F0
#define LAPIC_LVT_TIMER   0x320
#define LAPIC_LVT_LINT0   0x350
#define LAPIC_TIMER_INIT  0x380
#define LAPIC_TIMER_CUR   0x390
#define LAPIC_TIMER_DIV   0x3E0

#define APIC_BASE_X2APIC  (1ULL << 10)
#define APIC_BASE_ENABLE  (1ULL << 11)
#define SVR_ENABLE        (1u << 8)
#define LVT_MASKED        (1u << 16)
#define LVT_PERIODIC      (1u << 17)
#define LVT_EXTINT        (7u << 8)
#define TIMER_DIV_BY_16   0x3

static volatile uint32_t* g_lapic;
static bool     g_x2apic;
static bool     g_enabled;
static uint32_t g_countsPerMs;
static volatile uint64_t g_ticks;

static uint32_t LapicRead(uint32_t reg) {
    if (g_x2apic) return (uint32_t) MSR_Read(MSR_X2APIC_BASE + (reg >> 4));
    return g_lapic[reg / 4];
}

static void LapicWrite(uint32_t reg, uint32_t value) {
    if (g_x2apic) MSR_Write(MSR_X2APIC_BASE + (reg >> 4), value);
    else          g_lapic[reg / 4] = value;
}

bool APIC_IsEnabled(void)       { return g_enabled; }
void APIC_EndOfInterrupt(void)  { LapicWrite(LAPIC_EOI, 0); }
uint32_t APIC_GetId(void)       { uint32_t id = LapicRead(LAPIC_ID); return g_x2apic ? id : id >> 24; }
void APIC_TimerTick(void)       { g_ticks++; }
uint64_t APIC_GetUptimeMs(void) { return g_ticks; }

// Halts until the APIC timer has ticked the requested number of
// milliseconds.
void APIC_Sleep(uint64_t ms) {
    uint64_t target = g_ticks + ms;
    while (g_ticks < target) asm volatile("hlt");
}

// Measures the LAPIC timer against the PIT over a short interval and
// returns the number of timer counts per millisecond.
static uint32_t CalibrateTimer(void) {
    const uint32_t pitTicks = 20;

    LapicWrite(LAPIC_TIMER_DIV, TIMER_DIV_BY_16);
    LapicWrite(LAPIC_LVT_TIMER, LVT_MASKED | APIC_VECTOR_TIMER);

    uint64_t t = PIT_GetTicks();
    while (PIT_GetTicks() == t) asm volatile("hlt");

    LapicWrite(LAPIC_TIMER_INIT, 0xFFFFFFFFu);
    uint64_t start = PIT_GetTicks();
    while (PIT_GetTicks() - start < pitTicks) asm volatile("hlt");

    uint32_t remainig = LapicRead(LAPIC_TIMER_CUR);
    LapicWrite(LAPIC_TIMER_INIT, 0);

    uint64_t elapsed = 0xFFFFFFFFull - remainig;
    return (uint32_t)(elapsed * PIT_GetFrequency() / ((uint64_t) pitTicks * 1000));
}

// Enables the local APIC (x2APIC or MMIO), initializes the IOAPIC,
// calibrates the timer and switches the PIC IRQs over to APIC delivery.
bool APIC_Init(const RSDP2 *rsdp) {
    uint32_t a, b, c, d;
    asm volatile("cpuid": "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(1), "c"(0));
    if (!(d & (1u << 9))) return false;

    const MADTHeader* madt = ACPI_FindTable(rsdp, "APIC");
    if (madt == NULL) return false;

    uint64_t base = MSR_Read(MSR_APIC_BASE);
    if (!(base & APIC_BASE_ENABLE)) {
        base |= APIC_BASE_ENABLE;
        MSR_Write(MSR_APIC_BASE, base);
    }
    g_x2apic = (base & APIC_BASE_X2APIC) != 0;
    if (!g_x2apic) {
        g_lapic = VMM_MapMMIO(base & 0x000FFFFFFFFFF000ULL, 0x1000);
        if (g_lapic == NULL) return false;
    }

    if (!IOAPIC_Init(madt)) return false;
     // While the PIC is still in use, LINT0 must pass its interrupts through (virtual wire).
    LapicWrite(LAPIC_LVT_LINT0, LVT_EXTINT);
    LapicWrite(LAPIC_TPR, 0);
    LapicWrite(LAPIC_SVR, SVR_ENABLE | APIC_VECTOR_SPURIOUS);

    g_countsPerMs = CalibrateTimer();
    if (g_countsPerMs == 0) return false;

    // --- switch over, with interrupts off ---
    asm volatile("cli");
    INT_PIC_Disable();
    LapicWrite(LAPIC_LVT_LINT0, LVT_EXTINT | LVT_MASKED);

    // drain the keyboard buffer
    while (IO_InByte(0x64) & 1) (void) IO_InByte(0x60);
    if (!IOAPIC_RouteISA(1, 0x21, APIC_GetId())) {
        asm volatile("sti");
        return false;
    }

    // handlers now EOI the LAPIC
    g_enabled = true;
    LapicWrite(LAPIC_TIMER_DIV, TIMER_DIV_BY_16);
    LapicWrite(LAPIC_LVT_TIMER, APIC_VECTOR_TIMER | LVT_PERIODIC);
    LapicWrite(LAPIC_TIMER_INIT, g_countsPerMs);
    asm volatile("sti");
    return true;
}
