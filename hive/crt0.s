.section .text.start, "ax"
.globl _start
_start:
    xor     %ebp, %ebp
    and     $-16, %rsp              # the kernel hands us an aligned stack; be safe anyway
    call    gonj_start              # RDI = start argument from the kernel
    ud2

.section .note.GNU-stack,"",@progbits
