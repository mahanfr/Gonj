#include <stdint.h>
#include <stdbool.h>
#include "bitmap.h"
#include "../memory.h"

static uint64_t Popcount64(uint64_t x) {
    x = x - ((x >> 1) & 0x5555555555555555ULL);
    x = (x & 0x3333333333333333ULL) + ((x >> 2) & 0x3333333333333333ULL);
    x = (x + (x >> 4)) & 0x0F0F0F0F0F0F0F0FULL;
    return (x * 0x0101010101010101ULL) >> 56;
}

bool Bitmap_Get(Bitmap* b, uint64_t index) {
    if (index >= (uint64_t) b->size * 8) return true;
    return (b->buffer[index >> 3] >> (index & 7)) & 1;
}

bool Bitmap_Set(Bitmap* b, uint64_t index, bool value) {
    if (index >= (uint64_t) b->size * 8) return false;
    uint8_t mask = (uint8_t)(1u << (index & 7));
    if (value) b->buffer[index >> 3] |= mask;
    else       b->buffer[index >> 3] &= (uint8_t) ~mask;
    return true;
}

void Bitmap_SetRange(Bitmap* b, uint64_t start, uint64_t count, bool value) {
    uint64_t end = start + count;
    uint64_t max = (uint64_t) b->size * 8;
    if (end > max) end = max;

    while (start < end && (start & 7)) Bitmap_Set(b, start++, value);

    uint64_t bytes = (end - start) / 8;
    if (bytes) {
        MEM_Set(b->buffer + (start >> 3), value ? 0xFF : 0x00, bytes);
        start += bytes * 8;
    }

    while (start < end) Bitmap_Set(b, start++, value);
}

int64_t Bitmap_FindFirstClear(const Bitmap* b, uint64_t startIndex) {
    const uint64_t* words = (const uint64_t*) b->buffer;
    uint64_t wordCount = b->size / 8;
    uint64_t w = startIndex / 64;
    if (w >= wordCount) return -1;

    uint64_t candidates = ~words[w] & (~0ULL << (startIndex % 64));
    for (;;) {
        if (candidates) return (int64_t)(w * 64 + (uint64_t) __builtin_ctzll(candidates));
        if (++w >= wordCount) return -1;
        candidates = ~words[w];
    }
}

uint64_t Bitmap_CountClear(const Bitmap* b) {
    const uint64_t* words = (const uint64_t*) b->buffer;
    uint64_t set = 0;
    for (uint64_t i = 0; i < b->size / 8; i++) set += Popcount64(words[i]);
    return (uint64_t) b->size * 8 - set;
}
