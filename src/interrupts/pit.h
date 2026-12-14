#ifndef SCHEDULING_PIT_HEADER
#define SCHEDULING_PIT_HEADER

#include <stdint.h>

#define PIT_BASE_FREQUENCY 1193182ULL

void     PIT_SetDivisor  (uint32_t divisor);
void     PIT_SetFrequency(uint32_t hz);
uint32_t PIT_GetFrequency(void);
uint64_t PIT_GetTicks    (void);
uint64_t PIT_GetUptimeMs (void);
void     PIT_Sleep       (uint64_t milliseconds);
void     PIT_Tick        (void);

#endif
