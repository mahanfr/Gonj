#include "intr.h"

void InitializeInterrupts(void) {
    IDT_InitInterruptTable();

    INTH_SetInterruptHandler(0xE, (uint64_t) INT_PageFaultHandler);
    INTH_SetInterruptHandler(0x8, (uint64_t) INT_DoubleFaultHandler);
    INTH_SetInterruptHandler(0xD, (uint64_t) INT_GPFaultHandler);
    INTH_SetInterruptHandler(0x21, (uint64_t) INT_KeyboardIntHandler);
    INTH_SetInterruptHandler(0x20, (uint64_t) INT_PIT_Handler);
    PIT_SetDivisor(2000);

    IDTR idtr = IDT_GetInterruptTable();
    asm("lidt %0" :: "m" (idtr));

    INT_PIC_Remap(0x20, 0x28);
}

