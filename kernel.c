#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "src/common/uefi_data.h"
#include "src/graphics/basic_graphics.h"

extern uint64_t _KernelStart;
extern uint64_t _KernelEnd;

void _start(UEFIBootData* uefiBootData) {
    (void) BG_Init(uefiBootData);
    BG_SetBgColor(0xFF181818);
    BG_ClearBg();
    print("Hello World From Kernel!\n");
}
