#ifndef INTERRUPT_HANDLER_HEADER
#define INTERRUPT_HANDLER_HEADER

#include <stdint.h>

void INTH_SetInterruptHandler(uint8_t table_entry, uint64_t pointer_func);
void INTH_SetIST(uint8_t vector, uint8_t ist);

#endif
