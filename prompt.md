Project Path: gonj

Source Tree:

```txt
gonj
├── Makefile
├── assets
│   └── cp850-8x16.psf
├── boot.s
├── bootloader
│   └── grub.cfg
├── kernel.c
├── linker.ld
└── src
    ├── boot_data.h
    ├── font.c
    └── font.h

```

`Makefile`:

```
LD = ld
CC = gcc
CFLAGS = -Wall -Wextra
C_KERNEL_FLAGS = -ffreestanding -fno-pic -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables
BUILD_FOLDER = build
ISODIR = $(BUILD_FOLDER)/isodir

.PHONY: build bundle run

build: boot.s kernel.c
	$(CC) -m32 -c boot.s -o $(BUILD_FOLDER)/boot.o
	$(CC) -m32 -c src/font.c -o $(BUILD_FOLDER)/font.o
	$(CC) -m32 -c kernel.c -o $(BUILD_FOLDER)/kernel.o $(C_KERNEL_FLAGS) -O2 $(CFLAGS)
	$(LD) -m elf_i386 -T linker.ld -o $(BUILD_FOLDER)/gonj.bin $(BUILD_FOLDER)/boot.o $(BUILD_FOLDER)/kernel.o $(BUILD_FOLDER)/font.o

bundle: build
	mkdir -p $(ISODIR)/boot/grub
	cp $(BUILD_FOLDER)/gonj.bin $(ISODIR)/boot/gonj.bin
	cp bootloader/grub.cfg $(ISODIR)/boot/grub/grub.cfg
	grub-mkrescue -o $(BUILD_FOLDER)/gonj.iso $(ISODIR)

run: build bundle
	qemu-system-x86_64 -cpu qemu64 -machine q35 \
    -drive if=pflash,format=raw,unit=0,file=./bootloader/OVMFbin/OVMF_CODE.fd,readonly=on \
    -drive if=pflash,format=raw,unit=1,file=./bootloader/OVMFbin/OVMF_VARS.fd \
    -drive file=$(BUILD_FOLDER)/gonj.iso,format=raw,if=none,media=cdrom,id=cd0,readonly=on \
    -device ide-cd,drive=cd0,bootindex=1 \
    -net none -m 256M \
    -k en-us \

```
`boot.s`:

```s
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

```
`bootloader/grub.cfg`:

```cfg
menuentry "gonj" {
    multiboot2 /boot/gonj.bin
}

```
`kernel.c`:

```c
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "src/font.h"

typedef struct {
    uint32_t total_size;
    uint32_t reserved;
} __attribute__((packed)) multiboot2_info_t;

typedef struct {
    uint32_t type;
    uint32_t size;
} __attribute__((packed)) multiboot2_tag_t;

typedef struct {
    uint32_t type;
    uint32_t size;
    uint64_t framebuffer_addr;
    uint32_t framebuffer_pitch;
    uint32_t framebuffer_width;
    uint32_t framebuffer_height;
    uint8_t  framebuffer_bpp;
    uint8_t  framebuffer_type;
    uint8_t  red_field_position;
    uint8_t  red_mask_size;
    uint8_t  green_field_position;
    uint8_t  green_mask_size;
    uint8_t  blue_field_position;
    uint8_t  blue_mask_size;
} __attribute__((packed)) multiboot2_tag_framebuffer_t;

extern uint32_t multiboot_info_ptr;

static multiboot2_tag_framebuffer_t* find_framebuffer_tag(void) {
    uint8_t* ptr = (uint8_t*)multiboot_info_ptr;
    multiboot2_info_t* info = (multiboot2_info_t*)ptr;
    ptr += sizeof(multiboot2_info_t);

    while (ptr < (uint8_t*)multiboot_info_ptr + info->total_size) {
        multiboot2_tag_t* tag = (multiboot2_tag_t*)ptr;
        if (tag->type == 0) break;
        if (tag->type == 8) {
            return (multiboot2_tag_framebuffer_t*)tag;
        }
        ptr += (tag->size + 7) & ~7;
    }
    return NULL;
}

static uint8_t* fb_addr;
static uint32_t fb_pitch, fb_width, fb_height, fb_bpp;
static uint32_t terminal_row, terminal_column;

static uint32_t get_pixel_color(uint8_t r, uint8_t g, uint8_t b) {
    return (r << 16) | (g << 8) | b;
}

static void put_pixel(int x, int y, uint32_t color) {
    uint8_t* pixel = fb_addr + y * fb_pitch + x * (fb_bpp / 8);
    *((uint32_t*)pixel) = color;
}

void terminal_putchar(char c) {
    uint8_t* glyph = (uint8_t*)CONSOLE_FONT[(size_t)c];

    for (int y = 0; y < 16; y++) {
        uint8_t row = glyph[y];
        for (int x = 0; x < 8; x++) {
            bool on = (row >> (7 - x)) & 1;
            uint32_t color = on ? get_pixel_color(255, 255, 255) : get_pixel_color(0, 0, 0);
            put_pixel(terminal_column * 8 + x, terminal_row * 16 + y, color);
        }
    }

    terminal_column++;
    if (terminal_column >= fb_width / 8) {
        terminal_column = 0;
        terminal_row++;
        if (terminal_row >= fb_height / 16) {
            terminal_row = 0;
        }
    }
}

void terminal_writestring(const char* data) {
    for (size_t i = 0; data[i] != '\0'; i++)
        terminal_putchar(data[i]);
}

void kernel_main(void) {
    multiboot2_tag_framebuffer_t* fb_tag = find_framebuffer_tag();
    if (fb_tag) {
        fb_addr = (uint8_t*)(uintptr_t)fb_tag->framebuffer_addr;
        fb_pitch = fb_tag->framebuffer_pitch;
        fb_width = fb_tag->framebuffer_width;
        fb_height = fb_tag->framebuffer_height;
        fb_bpp = fb_tag->framebuffer_bpp;
    }

    terminal_row = 0;
    terminal_column = 0;
    terminal_writestring("Hello, Framebuffer World!");
}

```
`linker.ld`:

```ld
ENTRY(_start)

SECTIONS
{
    . = 1M;

    .text BLOCK(4K) : ALIGN(4K)
    {
        *(.multiboot2)
        *(.text)
    }

    .rodata BLOCK(4K) : ALIGN(4K)
    {
        *(.rodata)
    }

    .data BLOCK(4K) : ALIGN(4K)
    {
        *(.data)
    }

    .bss BLOCK(4K) : ALIGN(4K)
    {
        *(COMMON)
        *(.bss)
    }
}

```
`src/boot_data.h`:

```h
#ifndef BOOT_DATA_HEADER
#define BOOT_DATA_HEADER
#include "font.h"
#include <stdint.h>

typedef struct {
    uint8_t* addr;
    uint32_t pitch;
    uint32_t width;
    uint32_t height;
    uint32_t bpp;
} FrameBuffer;

typedef struct {
    PSF1_FONT* consoleFont;
    FrameBuffer fb;
} BootData;

#endif // !BOOT_DATA_HEADER

```
`src/font.c`:

```c

const unsigned char CONSOLE_FONT[256][16] = {...}
};

```
`src/font.h`:

```h
#ifndef CONSOLE_FONT_HEADER
#define CONSOLE_FONT_HEADER

extern const unsigned char CONSOLE_FONT[256][16];;

#endif

```
