#include "panic.h"
#include "graphics/basic_graphics.h"

void Panic(const char* msg) {
    asm volatile("cli");
    BG_SetBgColor(0xFF2B1E19);
    BG_ClearBg();
    BG_ResetCursor();
    print("---- KERNEL PANIC ----\nError: %s\n", msg);
    for (;;) asm volatile("hlt");
}

void PanicFault(const char* msg, const InterruptFrame* f, uint64_t err, uint64_t cr2) {
    asm volatile("cli");
    BG_SetBgColor(0xFF2B1E19);
    BG_ClearBg();
    BG_ResetCursor();
    print("---- KERNEL PANIC ----\n");
    print("Error:  %s\n", msg);
    print("RIP:    %llX   CS: %llX\n", (unsigned long long) f->rip, (unsigned long long) f->cs);
    print("RFLAGS: %llX   RSP: %llX\n", (unsigned long long) f->rflags, (unsigned long long) f->rsp);
    print("ERR:    %llX\n", (unsigned long long) err);
    if (cr2) {
        print("CR2:    %llX  (%s, %s)\n", (unsigned long long) cr2,
              (err & 1) ? "protection violation" : "page not present",
              (err & 2) ? "write" : "read");
    }
    for (;;) asm volatile("hlt");
}
