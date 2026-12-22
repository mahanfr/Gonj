#include "str.h"

size_t Utf16ToUtf8(const uint16_t* src, size_t n, char* dst, size_t cap) {
    size_t o = 0;
    if (cap == 0) return 0;

    for (size_t i = 0; i < n; i++) {
        uint32_t c = src[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < n && src[i + 1] >= 0xDC00 && src[i + 1] < 0xE000) {
            c = 0x10000 + ((c - 0xD800) << 10) + (uint32_t)(src[i + 1] - 0xDC00);
            i++;
        }

        uint8_t t[4];
        size_t len;
        if (c < 0x80) {
            t[0] = (uint8_t) c;
            len = 1;
        } else if (c < 0x800) {
            t[0] = (uint8_t)(0xC0 | (c >> 6));
            t[1] = (uint8_t)(0x80 | (c & 0x3F));
            len = 2;
        } else if (c < 0x10000) {
            t[0] = (uint8_t)(0xE0 | (c >> 12));
            t[1] = (uint8_t)(0x80 | ((c >> 6) & 0x3F));
            t[2] = (uint8_t)(0x80 | (c & 0x3F));
            len = 3;
        } else {
            t[0] = (uint8_t)(0xF0 | (c >> 18));
            t[1] = (uint8_t)(0x80 | ((c >> 12) & 0x3F));
            t[2] = (uint8_t)(0x80 | ((c >> 6) & 0x3F));
            t[3] = (uint8_t)(0x80 | (c & 0x3F));
            len = 4;
        }

        if (o + len + 1 > cap) break;
        for (size_t j = 0; j < len; j++) dst[o++] = (char) t[j];
    }
    dst[o] = 0;
    return o;
}
