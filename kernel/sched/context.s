.code64
.text

# void Context_Switch(uint64_t* prevKsp /*rdi*/, uint64_t nextKsp /*rsi*/)
# Saves the callee-saved registers on the current kernel stack, stores RSP in *prevKsp,
# loads nextKsp and restores the other thread's registers. Frame layout (low -> high):
# r15 r14 r13 r12 rbx rbp <return address>
.globl Context_Switch
.type Context_Switch, @function
Context_Switch:
    pushq   %rbp
    pushq   %rbx
    pushq   %r12
    pushq   %r13
    pushq   %r14
    pushq   %r15
    movq    %rsp, (%rdi)
    movq    %rsi, %rsp
    popq    %r15
    popq    %r14
    popq    %r13
    popq    %r12
    popq    %rbx
    popq    %rbp
    ret
    .size Context_Switch, . - Context_Switch

# First code a new kernel thread runs (Context_Switch "returns" here).
# r12 = argument, rbx = function.
.globl KernelThreadStart
KernelThreadStart:
    sti
    movq    %r12, %rdi
    call    *%rbx
    call    Thread_Exit
    ud2

.section .note.GNU-stack,"",@progbits
