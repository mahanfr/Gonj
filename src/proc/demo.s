.code64
.section .rodata

# Syscalls: SYS_LOG=1 (rdi=ptr, rsi=len)  SYS_YIELD=2  SYS_SLEEP=3 (rdi=ms)  SYS_EXIT=4
# Position independent: code and text are copied together to AS_USER_BASE.

.globl DemoA, DemoAEnd
DemoA:
1:  lea     2f(%rip), %rdi
    mov     $(3f - 2f), %esi
    mov     $1, %eax
    syscall
    mov     $400, %edi
    mov     $3, %eax
    syscall
    jmp     1b
2:  .ascii  "A: hello, sleeping 400 ms"
3:
DemoAEnd:

.globl DemoB, DemoBEnd
DemoB:
1:  lea     2f(%rip), %rdi
    mov     $(3f - 2f), %esi
    mov     $1, %eax
    syscall
    mov     $250, %edi
    mov     $3, %eax
    syscall
    jmp     1b
2:  .ascii  "B: hello, sleeping 250 ms"
3:
DemoBEnd:

# Never makes a syscall: only the timer interrupt can take the CPU away from it.
.globl DemoHog, DemoHogEnd
DemoHog:
    xor     %rbx, %rbx
1:  inc     %rbx
    jmp     1b
DemoHogEnd:

# Logs once, then executes a privileged instruction: must be killed, not panic the kernel.
.globl DemoCrash, DemoCrashEnd
DemoCrash:
    lea     2f(%rip), %rdi
    mov     $(3f - 2f), %esi
    mov     $1, %eax
    syscall
    hlt
2:  .ascii  "C: about to execute HLT"
3:
DemoCrashEnd:

# Logs and exits cleanly: its kernel stack and address space must be freed afterwards.
.globl DemoShort, DemoShortEnd
DemoShort:
    lea     2f(%rip), %rdi
    mov     $(3f - 2f), %esi
    mov     $1, %eax
    syscall
    mov     $4, %eax
    xor     %edi, %edi
    syscall
2:  .ascii  "S: short-lived, exiting"
3:
DemoShortEnd:

# Passes kernel and unmapped addresses to SYS_LOG: both must fail with -1.
.globl DemoBad, DemoBadEnd
DemoBad:
    xor     %edi, %edi                  # address 0: kernel range
    mov     $16, %esi
    mov     $1, %eax
    syscall
    cmp     $-1, %rax
    jne     9f
    movabs  $0x8000800000, %rdi         # inside the user range but not mapped
    mov     $16, %esi
    mov     $1, %eax
    syscall
    cmp     $-1, %rax
    jne     9f
    lea     2f(%rip), %rdi
    mov     $(3f - 2f), %esi
    jmp     8f
9:  lea     4f(%rip), %rdi
    mov     $(5f - 4f), %esi
8:  mov     $1, %eax
    syscall
    mov     $4, %eax
    xor     %edi, %edi
    syscall
2:  .ascii  "X: bad pointers rejected"
3:
4:  .ascii  "X: BAD POINTER ACCEPTED"
5:
DemoBadEnd:

# Keeps a pid-specific pattern in r12/r13/xmm0/xmm15 for millions of iterations while the timer
# preempts it and other processes run: any register/FPU state leak between threads shows up here.
.globl DemoSse, DemoSseEnd
DemoSse:
    mov     $5, %eax                    # SYS_GETPID
    syscall
    mov     %rax, %r12
    mov     %rax, %r13
    not     %r13
    movq    %rax, %xmm0
    punpcklqdq %xmm0, %xmm0
    movdqa  %xmm0, %xmm15
    mov     $4000000, %ecx
1:  movq    %xmm0, %rdx
    cmp     %rdx, %r12
    jne     9f
    movq    %xmm15, %rdx
    cmp     %rdx, %r12
    jne     9f
    mov     %r13, %rdx
    not     %rdx
    cmp     %rdx, %r12
    jne     9f
    dec     %ecx
    jnz     1b
    lea     2f(%rip), %rdi
    mov     $(3f - 2f), %esi
    jmp     8f
9:  lea     4f(%rip), %rdi
    mov     $(5f - 4f), %esi
8:  mov     $1, %eax
    syscall
    mov     $4, %eax
    xor     %edi, %edi
    syscall
2:  .ascii  "Y: sse+gpr state intact"
3:
4:  .ascii  "Y: STATE CORRUPTED"
5:
DemoSseEnd:

.section .note.GNU-stack,"",@progbits
