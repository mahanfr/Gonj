#ifndef COMMON_GRAPHICS_HEADER
#define COMMON_GRAPHICS_HEADER
#include <stdint.h>

typedef struct {
    void* baseAddress;
    uint64_t bufferSize;
    uint32_t width;
    uint32_t height;
    uint32_t pixelPerScanLine;
} FrameBuffer;

typedef struct {
     long x;
     long y;
} Point;

#endif
