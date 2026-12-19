.code64
.text

# Kernel stack top / user RSP scratch inside PerCpu (checked by static asserts in syscall.c).
.set PERCPU_KERNEL_STACK, 16
.set PERCPU_USER_RSP,     24

.macro ISR_NOERR vec
isr\vec:
    pushq   $0
    pushq   $\vec
    jmp     IsrCommon
.endm

.macro ISR_ERR vec
isr\vec:
    pushq   $\vec
    jmp     IsrCommon
.endm

ISR_NOERR 0
ISR_NOERR 1
ISR_NOERR 2
ISR_NOERR 3
ISR_NOERR 4
ISR_NOERR 5
ISR_NOERR 6
ISR_NOERR 7
ISR_ERR   8
ISR_NOERR 9
ISR_ERR   10
ISR_ERR   11
ISR_ERR   12
ISR_ERR   13
ISR_ERR   14
ISR_NOERR 15
ISR_NOERR 16
ISR_ERR   17
ISR_NOERR 18
ISR_NOERR 19
ISR_NOERR 20
ISR_ERR   21
ISR_NOERR 22
ISR_NOERR 23
ISR_NOERR 24
ISR_NOERR 25
ISR_NOERR 26
ISR_NOERR 27
ISR_NOERR 28
ISR_ERR   29
ISR_ERR   30
ISR_NOERR 31
ISR_NOERR 32        # 0x20 PIT
ISR_NOERR 33        # 0x21 keyboard
ISR_NOERR 64        # 0x40 APIC timer
ISR_NOERR 80
ISR_NOERR 81
ISR_NOERR 82
ISR_NOERR 83
ISR_NOERR 84
ISR_NOERR 85
ISR_NOERR 86
ISR_NOERR 87
ISR_NOERR 88
ISR_NOERR 89
ISR_NOERR 90
ISR_NOERR 91
ISR_NOERR 92
ISR_NOERR 93
ISR_NOERR 94
ISR_NOERR 95
ISR_NOERR 255       # 0xFF APIC spurious

# Stack on entry: vector, error, rip, cs, rflags, rsp, ss
IsrCommon:
    testb   $3, 24(%rsp)            # came from ring 3?
    jz      IsrBody
    swapgs                          # kernel GS_BASE <-> user GS_BASE
IsrBody:
    pushq   %rax
    pushq   %rbx
    pushq   %rcx
    pushq   %rdx
    pushq   %rsi
    pushq   %rdi
    pushq   %rbp
    pushq   %r8
    pushq   %r9
    pushq   %r10
    pushq   %r11
    pushq   %r12
    pushq   %r13
    pushq   %r14
    pushq   %r15
    subq    $512, %rsp
    fxsave  (%rsp)                  # rsp is 16-byte aligned here (see trapframe.h: 688 bytes)
    cld
    movq    %rsp, %rdi              # TrapFrame*
    call    IsrDispatch

# Also the "return address" of a brand-new user thread (see Thread_CreateUser).
.globl IntExit
IntExit:
    fxrstor (%rsp)
    addq    $512, %rsp
    popq    %r15
    popq    %r14
    popq    %r13
    popq    %r12
    popq    %r11
    popq    %r10
    popq    %r9
    popq    %r8
    popq    %rbp
    popq    %rdi
    popq    %rsi
    popq    %rdx
    popq    %rcx
    popq    %rbx
    popq    %rax
    addq    $16, %rsp               # vector + error
    testb   $3, 8(%rsp)             # returning to ring 3?
    jz      1f
    swapgs
1:  iretq

# SYSCALL entry. On entry: RCX = user RIP, R11 = user RFLAGS, RSP = user stack,
# interrupts masked (SFMASK). Builds the same frame as an interrupt and returns through iretq.
.globl SyscallEntry
SyscallEntry:
    swapgs
    movq    %rsp, %gs:PERCPU_USER_RSP
    movq    %gs:PERCPU_KERNEL_STACK, %rsp
    pushq   $0x1B                   # ss  (user data)
    pushq   %gs:PERCPU_USER_RSP     # rsp
    pushq   %r11                    # rflags
    pushq   $0x23                   # cs  (user code)
    pushq   %rcx                    # rip
    pushq   $0                      # error
    pushq   $0x80                   # vector (pseudo)
    jmp     IsrBody                 # GS already swapped

.section .rodata
.globl IsrStubTable
.align 8
IsrStubTable:
    .quad isr0,  isr1,  isr2,  isr3,  isr4,  isr5,  isr6,  isr7
    .quad isr8,  isr9,  isr10, isr11, isr12, isr13, isr14, isr15
    .quad isr16, isr17, isr18, isr19, isr20, isr21, isr22, isr23
    .quad isr24, isr25, isr26, isr27, isr28, isr29, isr30, isr31

# PIT, keyboard, APIC timer, APIC spurious
.globl IsrStubIrqTable
IsrStubIrqTable:
    .quad isr32, isr33, isr64, isr255

.globl IsrStubUserIrqTable
IsrStubUserIrqTable:
    .quad isr80, isr81, isr82, isr83, isr84, isr85, isr86, isr87
    .quad isr88, isr89, isr90, isr91, isr92, isr93, isr94, isr95

.section .note.GNU-stack,"",@progbits
