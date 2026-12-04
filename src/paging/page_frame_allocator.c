#include "page_frame_allocator.h"
#include "../memory.h"
#include "../common/uefi_memory.h"
#include "../utils/bitmap.h"
#include <stddef.h>
#include <stdint.h>

#define EFI_CONVENTIONAL_MEMORY 7
#define LOW_MEMORY_BYTES (1024ULL * 1024ULL)

static Bitmap   g_bitmap;
static uint64_t g_bitmapPhys;
static uint64_t g_bitmapPages;
static uint64_t g_totalPages;
static uint64_t g_freePages;
static uint64_t g_usedPages;
static uint64_t g_reservedPages;
static uint64_t g_hint;
static uint64_t g_initialized = false;

bool PFA_InitEfiMemoryMap(EFIMemoryDescriptor *mmap, size_t entries, size_t descSize) {
    if (g_initialized) return true;

    uint64_t top = MEM_GetHighestAddress(mmap, entries, descSize);
    g_totalPages = top / MEM_FRAME_SIZE;
    if (g_totalPages == 0) return false;

    uint64_t bitmapBytes = ((g_totalPages + 63) / 64) * 8;
    g_bitmapPages = (bitmapBytes + MEM_FRAME_SIZE - 1) / MEM_FRAME_SIZE;

    uint64_t bitmapAddr = 0;
    for (size_t i = 0; i < entries; i++) {
        const EFIMemoryDescriptor* d =
            (const EFIMemoryDescriptor*) ((const uint8_t*) mmap + i * descSize);
        if (d->type != EFI_CONVENTIONAL_MEMORY) continue;
        uint64_t start = (uint64_t) d->physAddr;
        if (start < LOW_MEMORY_BYTES) continue;
        if (d->numPages < g_bitmapPages) continue;
        bitmapAddr = start;
        break;
    }
    if (bitmapAddr == 0) return false;

    g_bitmapPhys = bitmapAddr;
    g_bitmap.buffer = (uint8_t*) bitmapAddr;
    g_bitmap.size = bitmapBytes;

    MEM_Set(g_bitmap.buffer, 0xFF, bitmapBytes);

    for (size_t i=0; i < entries; i++) {
        const EFIMemoryDescriptor* d =
            (const EFIMemoryDescriptor*) ((const uint8_t*) mmap + i * descSize);
        if (d->type != EFI_CONVENTIONAL_MEMORY) continue;
        Bitmap_SetRange(&g_bitmap, (uint64_t) d->physAddr / MEM_FRAME_SIZE, d->numPages, false);
    }

    Bitmap_SetRange(&g_bitmap, 0, LOW_MEMORY_BYTES / MEM_FRAME_SIZE, true);
    Bitmap_SetRange(&g_bitmap, g_bitmapPhys / MEM_FRAME_SIZE, g_bitmapPages, true);

    g_freePages = Bitmap_CountClear(&g_bitmap);
    g_usedPages = 0;
    g_reservedPages = g_totalPages - g_freePages;
    Bitmap_Set(&g_bitmap, 0, true);
    g_hint = 1;
    // g_hint = 0;
    g_initialized = true;
    return true;
}

void* PFA_RequestContiguous(uint64_t count, uint64_t maxAddr) {
    if (count == 0) return NULL;
    uint64_t limit = maxAddr ? maxAddr / MEM_FRAME_SIZE : g_totalPages;
    if (limit > g_totalPages) limit = g_totalPages;

    uint64_t run = 0;
    for (uint64_t i = 1; i < limit; i++) {
        if (Bitmap_Get(&g_bitmap, i)) { run = 0; continue;}
        if (++run == count) {
            uint64_t first = i + 1 - count;
            Bitmap_SetRange(&g_bitmap, first, count, true);
            g_freePages -= count;
            g_usedPages += count;
            return (void*)(first * MEM_FRAME_SIZE);
        }
    }
    return NULL;
}

void* PFA_RequestPage(void) {
    int64_t index = Bitmap_FindFirstClear(&g_bitmap, g_hint);
    if (index < 0 && g_hint != 0) index = Bitmap_FindFirstClear(&g_bitmap, 0);
    if (index <= 0) return NULL;

    Bitmap_Set(&g_bitmap, (uint64_t) index, true);
    g_hint = (uint64_t) index;
    g_freePages --;
    g_usedPages ++;
    return (void*) ((uint64_t) index * MEM_FRAME_SIZE);
}

void PFA_LockPage(void* address) {
    uint64_t index = (uint64_t) address / MEM_FRAME_SIZE;
    if (index >= g_totalPages || Bitmap_Get(&g_bitmap, index)) return;
    Bitmap_Set(&g_bitmap, index, true);
    g_freePages --;
    g_usedPages ++;
}

void PFA_LockPages(void* address, uint64_t pageCount) {
    for (uint64_t i=0; i < pageCount; i++) {
        PFA_LockPage((void*)((uint64_t) address + i * MEM_FRAME_SIZE));
    }
}

void PFA_LockRange(uint64_t address, uint64_t bytes) {
    uint64_t first = address & ~(uint64_t) (MEM_FRAME_SIZE - 1);
    uint64_t end = (address + bytes + MEM_FRAME_SIZE - 1) & ~(uint64_t) (MEM_FRAME_SIZE - 1);
    PFA_LockPages((void*) first, (end - first)/ MEM_FRAME_SIZE);
}

void PFA_FreePage(void* address) {
    uint64_t addr = (uint64_t) address;
    uint64_t index = addr / MEM_FRAME_SIZE;

    if (index >= g_totalPages) return;
    if (addr < LOW_MEMORY_BYTES) return;
    if (addr >= g_bitmapPhys && addr < g_bitmapPhys + g_bitmapPages * MEM_FRAME_SIZE) return;
    if (!Bitmap_Get(&g_bitmap, index)) return;

    Bitmap_Set(&g_bitmap, index, false);
    g_freePages++;
    g_usedPages--;
    if (index < g_hint) g_hint = index;
}

void PFA_FreePages(void* address, uint64_t pageCount) {
    for(uint64_t i=0;i < pageCount; i++) {
        PFA_FreePage((void*)((uint64_t)address + i * MEM_FRAME_SIZE));
    }
}

uint64_t PFA_GetFreeMemorySize(void) { return g_freePages * MEM_FRAME_SIZE; }
uint64_t PFA_GetUsedMemorySize(void) { return g_usedPages * MEM_FRAME_SIZE; }
uint64_t PFA_GetReservedMemorySize(void) { return g_reservedPages * MEM_FRAME_SIZE; }

