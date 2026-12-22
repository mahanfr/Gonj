#ifndef APIC_IO_HEADER
#define APIC_IO_HEADER

#include <stdbool.h>
#include <stdint.h>
#include "../pci/madt.h"

bool IOAPIC_Init(const MADTHeader* madt);
bool IOAPIC_RouteISA(uint8_t usaIrq, uint8_t vector, uint32_t destApicId);
bool IOAPIC_RouteGsi(uint32_t gsi, uint8_t vector, uint32_t destApicId, bool activeLow, bool level);
void IOAPIC_SetMask(uint32_t gsi, bool masked);

#endif // !APIC_IO_HEADER
