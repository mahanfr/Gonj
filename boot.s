.set MAGIC, 0xE85250D6
.set ARCH, 0
.set LEN, (header_end - header_start)
.set CHECKSUM, 0x100000000 - (MAGIC + ARCH + LEN)

.section .multiboot2
header_start:
    .align 4
    .long MAGIC
    .long ARCH
    .long LEN
    .long CHECKSUM
    
    .align 8
    .short 5
    .short 0
    .long 20
    .long 1024
    .long 768
    .long 32

    .align 8
    .short 0
    .short 0
    .long 8
header_end:

.section .bss
.align 16
stack_bottom:
    .skip 16384
stack_top:

.section .text
.global _start
.type _start, @function
_start:
    mov $stack_top, %esp

    mov %ebx, multiboot_info_ptr
    call kernel_main

    cli
1:  hlt
    jmp 1b


.section .data
.global multiboot_info_ptr
multiboot_info_ptr:
    .long 0
