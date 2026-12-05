#include "idt.h"
#include <stdint.h>
#include "../paging/page_frame_allocator.h"
#include "../memory.h"

static IDTR g_idtr;

// Allocates and zeroes one page for the IDT and points the IDTR at it.
void IDT_InitInterruptTable(void) {
    g_idtr.size = 0x0FFF;
    void* page = PFA_RequestPage();
    MEM_Set64(page, 0, 4096);
    g_idtr.offset = (uint64_t) page;
}

IDTR IDT_GetInterruptTable(void) {
    return g_idtr;
}

// Splits a 64-bit handler address into the three offset fields of an
// IDT descriptor.
void IDT_SetOffset(IDTDescEntry* ide, uint64_t offset) {
    ide->offset0 = (uint16_t)  (offset & 0x000000000000ffff);
    ide->offset1 = (uint16_t) ((offset & 0x00000000ffff0000) >> 16);
    ide->offset2 = (uint32_t) ((offset & 0xffffffff00000000) >> 32);
}

uint64_t IDT_GetOffset(IDTDescEntry *ide) {
    uint64_t offset = 0;
    offset |= (uint64_t) ide->offset0;
    offset |= (uint64_t) ide->offset1 << 16;
    offset |= (uint64_t) ide->offset2 << 32;
    return offset;
}
