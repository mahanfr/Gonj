#ifndef UTILS_BITMAP_HEADER
#define UTILS_BITMAP_HEADER

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

typedef struct {
    size_t size;
    uint8_t* buffer;
} Bitmap;

bool     Bitmap_Get(Bitmap* bitmap,uint64_t index);
bool     Bitmap_Set(Bitmap* bitmap,uint64_t index, bool value);
void     Bitmap_SetRange(Bitmap* b, uint64_t start, uint64_t count, bool value);
int64_t  Bitmap_FindFirstClear(const Bitmap* b, uint64_t startIndex);
uint64_t Bitmap_CountClear(const Bitmap* b);

#endif
