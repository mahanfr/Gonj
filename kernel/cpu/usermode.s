.code64
.text
.globl UserMode_Enter
.type UserMode_Enter, @function
# void UserMode_Enter(uint64_t rip /*rdi*/, uint64_t rsp /*rsi*/)
# Builds an iretq frame. FS/GS are left alone on purpose: GS_BASE still points at this
# CPU's PerCpu (swapgs comes with the syscall/interrupt entry stubs).
UserMode_Enter:
    cli
    pushq   $0x1B
    pushq   %rsi
    pushq   $0x202
    pushq   $0x23
    pushq   %rdi
    xor     %eax, %eax
    xor     %ebx, %ebx
    xor     %ecx, %ecx
    xor     %edx, %edx
    xor     %esi, %esi
    xor     %edi, %edi
    xor     %ebp, %ebp
    xor     %r8d,  %r8d
    xor     %r9d,  %r9d
    xor     %r10d, %r10d
    xor     %r11d, %r11d
    xor     %r12d, %r12d
    xor     %r13d, %r13d
    xor     %r14d, %r14d
    xor     %r15d, %r15d
    iretq
    .size UserMode_Enter, . - UserMode_Enter
