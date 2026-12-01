#ifndef KERNEL_INIT_HEADER
#define KERNEL_INIT_HEADER
#include "common/uefi_data.h"
#include "common/uefi_memory.h"
#include "interrupts/idt.h"
#include "interrupts/interrupts.h"
#include "interrupts/interrupt_handler.h"
#include "scheduling/pit.h"

void InitializeVirtMemory(UEFIBootData* uefiBootData);

void InitializeInterrupts(void);

void InitializeACPI(UEFIBootData* uefiBootData);

#endif // !KERNEL_INIT_HEADER
