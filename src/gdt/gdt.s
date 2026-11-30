.code64
.text
.globl LoadGDT
.type LoadGDT, @function
LoadGDT:
    cli
    lgdt   (%rdi)
    mov    $0x10, %ax
    mov    %ax, %ds
    mov    %ax, %es
    mov    %ax, %fs
    mov    %ax, %gs
    mov    %ax, %ss
    pop    %rdi
    mov    $0x08, %rax
    push   %rax
    push   %rdi
    retfq
    sti
    ret
    .size LoadGDT, . - LoadGDT
