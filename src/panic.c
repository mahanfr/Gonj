#include "panic.h"
#include "graphics/terminal.h"

extern uint64_t _KernelStart;
extern uint64_t _KernelEnd;

// Walks the frame pointer chain and prints return addresses that fall
// inside the kernel image, stopping at malformed or out-of-range frames.
static void PrintBacktrace(const InterruptFrame* f) {
    uint64_t* rbp = (uint64_t*) __builtin_frame_address(0);
    uint64_t limit = f->rsp + 0x10000;

    print("Backtrace:\n");
    for (int i = 0; i < 12; i++) {
        if (((uint64_t) rbp & 7) || (uint64_t) rbp < 0x1000 || (uint64_t) rbp > limit) break;

        uint64_t ret = rbp[1];
        if (ret >= (uint64_t) &_KernelStart && ret < (uint64_t) &_KernelEnd) {
            print("  %llX\n", (unsigned long long) ret);
        }

        uint64_t* next = (uint64_t*) rbp[0];
        if (next <= rbp) break;
        rbp = next;
    }
}

// Disables interrupts, clears the screen and halts forever with the
// given message.
void Panic(const char* msg) {
    asm volatile("cli");
    Term_SetBgColor(0xFF2B1E19);
    Term_ClearBg();
    Term_ResetCursor();
    print("---- KERNEL PANIC ----\nError: %s\n", msg);
    for (;;) asm volatile("hlt");
}

// Prints the exception state (registers, error code, faulting address
// and backtrace) for a fatal fault, then halts the CPU.
void PanicFault(const char* msg, const InterruptFrame* f, uint64_t err, uint64_t cr2) {
    asm volatile("cli");
    Term_SetBgColor(0xFF2B1E19);
    Term_ClearBg();
    Term_ResetCursor();
    print("---- KERNEL PANIC ----\n");
    print("Error:  %s\n", msg);
    print("Mode:   %s\n", (f->cs & 3) ? "user" : "kernel");
    print("RIP:    %llX   CS: %llX\n", (unsigned long long) f->rip, (unsigned long long) f->cs);
    print("RFLAGS: %llX   RSP: %llX\n", (unsigned long long) f->rflags, (unsigned long long) f->rsp);
    print("ERR:    %llX\n", (unsigned long long) err);
    if (cr2) {
        print("CR2:    %llX  (%s, %s)\n", (unsigned long long) cr2,
              (err & 1) ? "protection violation" : "page not present",
              (err & 2) ? "write" : "read");
    }
    if (!(f->cs & 3)) PrintBacktrace(f);
    for (;;) asm volatile("hlt");
}
