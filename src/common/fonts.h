#ifndef COMMON_PSF1_FONTS_HEADER
#define COMMON_PSF1_FONTS_HEADER

#define PSF1_MAGIC0 0x36
#define PSF1_MAGIC1 0x04

typedef struct {
    unsigned char magic[2];
    unsigned char mode;
    unsigned char charsize;
} PSF1_HEADER;

typedef struct {
    PSF1_HEADER* psfHeader;
    void* glyphBuffer;
} PSF1_FONT;

#endif
