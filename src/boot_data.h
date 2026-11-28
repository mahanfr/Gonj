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
