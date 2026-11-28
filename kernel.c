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
