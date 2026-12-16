#ifndef COMMON_UEFI_DATA_HEADER
#define COMMON_UEFI_DATA_HEADER

#include "fonts.h"
#include "graphics.h"
#include <stdint.h>
#include "uefi_memory.h"
#include "rsdp.h"

typedef struct {
    FrameBuffer*         frameBuffer;
    PSF1_FONT*           consoleFont;
    EFIMemoryDescriptor* mMap;
    uint64_t             mMapSize;
    uint64_t             mMapDescSize;
    uint64_t             mMapEntries;
    RSDP2*               rsdp;
    void*                bundleBase;
    uint64_t             bundleSize;
} UEFIBootData;

#endif
