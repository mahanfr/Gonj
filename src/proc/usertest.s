.code64
.section .rodata

# Position independent: the kernel copies these bytes to AS_USER_BASE.
.globl UserTestLoop, UserTestLoopEnd
UserTestLoop:
    xor     %rbx, %rbx
1:  inc     %rbx
    jmp     1b
UserTestLoopEnd:

.globl UserTestGpf, UserTestGpfEnd
UserTestGpf:
    hlt                         # privileged -> #GP(0) from ring 3
UserTestGpfEnd:

.globl UserTestPf, UserTestPfEnd
UserTestPf:
    mov     $0x200000, %rax     # the kernel image: present but supervisor-only
    mov     (%rax), %rbx        # -> #PF, error code 0x5
UserTestPfEnd:
