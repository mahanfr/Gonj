#ifndef INTERRUPTS_TRAPFRAME_HEADER
#define INTERRUPTS_TRAPFRAME_HEADER

#include <stdint.h>

// Everything an interrupt, exception or syscall saves on the thread's kernel stack.
// The layout is shared with isr.s: change both or neither (isr.c has static asserts).
typedef struct {
    // FXSAVE image of the interrupted context
    uint8_t  fpu[512];
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rbp, rdi, rsi, rdx, rcx, rbx, rax;
    // error is 0 for vectors without one
    uint64_t vector, error;
    // pushed by the CPU (or built by SyscallEntry)
    uint64_t rip, cs, rflags, rsp, ss;
} __attribute__((aligned(16))) TrapFrame;

#endif // !INTERRUPTS_TRAPFRAME_HEADER
