/* User programs: static ELF, one segment per permission set, each starting on a page. */
OUTPUT_FORMAT(elf64-x86-64)
ENTRY(_start)

PHDRS
{
    text   PT_LOAD FLAGS(5);
    rodata PT_LOAD FLAGS(4);
    data   PT_LOAD FLAGS(6);
}

SECTIONS
{
    . = 0x8000000000;

    .text   : ALIGN(4K) { *(.text.start) *(.text .text.*) }            :text
    .rodata : ALIGN(4K) { *(.rodata .rodata.*) }                       :rodata
    .data   : ALIGN(4K) { *(.data .data.*) *(.got .got.plt) }          :data
    .bss    : ALIGN(4K) { *(.bss .bss.*) *(COMMON) }                   :data

    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.gnu*) }
}
