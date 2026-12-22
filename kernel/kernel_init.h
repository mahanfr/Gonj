#ifndef KERNEL_INIT_HEADER
#define KERNEL_INIT_HEADER
#include "boot/uefi_data.h"
#include "boot/uefi_memory.h"
#include "interrupts/idt.h"
#include "interrupts/interrupts.h"
#include "interrupts/interrupt_handler.h"
#include "interrupts/pit.h"

void InitializeVirtMemory(UEFIBootData* uefiBootData);

void InitializeInterrupts(void);

void InitializeACPI(UEFIBootData* uefiBootData);

void InitializeBundle(UEFIBootData* uefiBootData);

#endif // !KERNEL_INIT_HEADER
