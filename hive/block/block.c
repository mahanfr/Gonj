#include "block.h"
#include <stddef.h>
#include "../memory.h"
#include "../memory/heap.h"
#include "../stb_sprintf.h"
#include "../utils/bytes.h"
#include "../utils/str.h"

static BlockDev g_devs[BLOCK_MAX];
static uint32_t g_count;

BlockDev* Block_Add(const char* name, uint32_t sectorSize, uint64_t sectorCount, BlockReadFn read, void* ctx) {
    if (g_count >= BLOCK_MAX) return NULL;
    BlockDev* d = &g_devs[g_count++];
    MEM_Set(d, 0, sizeof(*d));
    Str_Copy(d->name, name, BLOCK_NAME_MAX);
    d->sectorSize  = sectorSize;
    d->sectorCount = sectorCount;
    d->read        = read;
    d->ctx         = ctx;
    return d;
}

BlockDev* Block_Find(const char* name) {
    for (uint32_t i = 0; i < g_count; i++)
        if (Str_Cmp(g_devs[i].name, name) == 0) return &g_devs[i];
    return NULL;
}

BlockDev* Block_Get(uint32_t index) { return index < g_count ? &g_devs[index] : NULL; }
uint32_t  Block_Count(void)         { return g_count; }

bool Block_Read(BlockDev* dev, uint64_t lba, uint32_t count, void* buf) {
    if (count == 0) return true;
    if (dev->sectorCount && (lba >= dev->sectorCount || count > dev->sectorCount - lba)) return false;
    return dev->read(dev, lba, count, buf);
}

static bool PartRead(BlockDev* self, uint64_t lba, uint32_t count, void* buf) {
    return Block_Read(self->parent, self->offset + lba, count, buf);
}

static void AddPartition(BlockDev* disk, uint32_t index, uint64_t start, uint64_t count) {
    if (count == 0) return;
    if (disk->sectorCount && (start >= disk->sectorCount || count > disk->sectorCount - start)) return;

    char name[BLOCK_NAME_MAX];
    stbsp_snprintf(name, (int) sizeof(name), "%sp%u", disk->name, index);
    BlockDev* p = Block_Add(name, disk->sectorSize, count, PartRead, NULL);
    if (p) { p->parent = disk; p->offset = start; }
}

static bool IsPow2(uint32_t v) { return v && !(v & (v - 1)); }

// A FAT/exFAT boot sector also ends in 0xAA55, so tell it apart from an MBR.
static bool LooksLikeVbr(const uint8_t* s) {
    if (memcmp(s + 3, "EXFAT   ", 8) == 0) return true;
    if (s[0] != 0xEB && s[0] != 0xE9) return false;
    uint32_t bps = Le16(s + 11);
    return bps >= 512 && bps <= 4096 && IsPow2(bps) && IsPow2(s[13]) && Le16(s + 14) != 0 && s[16] != 0;
}

static void ScanMbr(BlockDev* disk, const uint8_t* mbr) {
    for (uint32_t i = 0; i < 4; i++) {
        const uint8_t* e = mbr + 446 + 16 * i;
        uint8_t type = e[4];
        // extended partitions (logical drives) are not walked yet
        if (type == 0 || type == 0x05 || type == 0x0F || type == 0x85) continue;
        AddPartition(disk, i + 1, Le32(e + 8), Le32(e + 12));
    }
}

static void ScanGpt(BlockDev* disk, uint8_t* buf) {
    if (!Block_Read(disk, 1, 1, buf) || memcmp(buf, "EFI PART", 8) != 0) return;

    uint64_t tableLba  = Le64(buf + 72);
    uint32_t entries   = Le32(buf + 80);
    uint32_t entrySize = Le32(buf + 84);
    if (entrySize < 128 || entrySize > 512 || !IsPow2(entrySize)) return;
    if (entries > 128) entries = 128;

    uint64_t cached = UINT64_MAX;
    for (uint32_t i = 0; i < entries; i++) {
        uint64_t byteOff = (uint64_t) i * entrySize;
        uint64_t lba = tableLba + byteOff / 512;
        if (lba != cached) {
            if (!Block_Read(disk, lba, 1, buf)) return;
            cached = lba;
        }
        const uint8_t* e = buf + byteOff % 512;

        bool used = false;
        for (int k = 0; k < 16; k++) if (e[k]) used = true;     // type GUID all zero = unused
        if (!used) continue;

        uint64_t first = Le64(e + 32), last = Le64(e + 40);
        if (last < first) continue;
        AddPartition(disk, i + 1, first, last - first + 1);
    }
}

void Block_ScanPartitions(BlockDev* disk) {
    if (disk->sectorSize != 512) return;
    uint8_t* buf = MEM_Malloc(512);
    if (!buf) return;

    if (Block_Read(disk, 0, 1, buf) && buf[510] == 0x55 && buf[511] == 0xAA && !LooksLikeVbr(buf)) {
        if (buf[446 + 4] == 0xEE) ScanGpt(disk, buf);
        else                      ScanMbr(disk, buf);
    }
    MEM_Free(buf);
}
