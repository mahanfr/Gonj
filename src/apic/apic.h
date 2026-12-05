#ifndef APIC_HEADER
#define APIC_HEADER

#include <stdbool.h>
#include <stdint.h>
#include "../common/rsdp.h"

#define APIC_VECTOR_TIMER    0x40
#define APIC_VECTOR_SPURIOUS 0xFF

bool     APIC_Init(const RSDP2* rsdp);
bool     APIC_IsEnabled(void);
void     APIC_EndOfInterrupt(void);
uint32_t APIC_GetId(void);
void     APIC_TimerTick(void);
uint64_t APIC_GetUptimeMs(void);
void     APIC_Sleep(uint64_t ms);

#endif // !APIC_HEADER
