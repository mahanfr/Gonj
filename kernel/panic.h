#ifndef PANIC_HEADER
#define PANIC_HEADER

#include "interrupts/interrupts.h"
void Panic(const char* panic_message);
void PanicFault(const char* msg, const InterruptFrame* f, uint64_t err, uint64_t cr2);

#endif
