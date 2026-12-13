#include "fat.h"
#include "../memory.h"
#include "../memory/heap.h"
#include "../utils/bytes.h"
#include "../utils/str.h"

#define ATTR_VOLUME   0x08
#define ATTR_DIR      0x10
#define ATTR_LFN      0x0F
#define LFN_MAX_CHARS 260

typedef struct {
    Fs       base;
    uint32_t type;
    uint32_t bps, spc, clusterBytes;
    uint32_t fatStart;
    uint32_t rootStart, rootSectors;
    uint32_t dataStart;
    uint32_t clusterCount;
    uint8_t* fatCache;
    uint32_t fatCacheLba;
} FatFs;

static bool ReadSectors(FatFs* f, uint64_t lba, uint32_t count, void* buf) {
    return Block_Read(f->base.dev, lba, count, buf);
}

static bool ValidCluster(const FatFs* f, uint32_t c) { return c >= 2 && c < f->clusterCount + 2; }

static uint64_t ClusterLba(const FatFs* f, uint32_t cluster) {
    return (uint64_t) f->dataStart + (uint64_t)(cluster - 2) * f->spc;
}

static bool FatEntry(FatFs* f, uint32_t cluster, uint32_t* next) {
    uint32_t off = f->type == 12 ? cluster + cluster / 2 : f->type == 16 ? cluster * 2 : cluster * 4;
    uint32_t sector = f->fatStart + off / f->bps;
    uint32_t in = off % f->bps;

    if (f->fatCacheLba != sector) {
        if (!ReadSectors(f, sector, 2, f->fatCache)) return false;
        f->fatCacheLba = sector;
    }
    const uint8_t* p = f->fatCache + in;
    if (f->type == 12) {
        uint32_t v = (uint32_t)(p[0] | (p[1] << 8));
        *next = (cluster & 1) ? v >> 4 : v & 0xFFF;
    } else if (f->type == 16) {
        *next = Le16(p);
    } else {
        *next = Le32(p) & 0x0FFFFFFF;
    }
    return true;
}

// Advances along a chain. False at end-of-chain, bad/free entries or I/O errors.
static bool NextCluster(FatFs* f, uint32_t* cluster) {
    uint32_t next;
    if (!FatEntry(f, *cluster, &next) || !ValidCluster(f, next)) return false;
    *cluster = next;
    return true;
}

static char CaseFix(uint8_t c, bool lower) {
    return (lower && c >= 'A' && c <= 'Z') ? (char)(c + 32) : (char) c;
}

// 8.3 name -> "NAME.EXT", honouring the NT lower-case flags.
static void ShortName(const uint8_t* e, char* out) {
    bool lowBase = (e[12] & 0x08) != 0, lowExt = (e[12] & 0x10) != 0;
    uint32_t o = 0;

    uint32_t nb = 8;
    while (nb > 0 && e[nb - 1] == ' ') nb--;
    for (uint32_t i = 0; i < nb; i++) {
        uint8_t c = e[i];
        if (i == 0 && c == 0x05) c = 0xE5;
        out[o++] = CaseFix(c, lowBase);
    }
    uint32_t ne = 3;
    while (ne > 0 && e[8 + ne - 1] == ' ') ne--;
    if (ne) {
        out[o++] = '.';
        for (uint32_t i = 0; i < ne; i++) out[o++] = CaseFix(e[8 + i], lowExt);
    }
    out[o] = 0;
}

static uint8_t ShortSum(const uint8_t* e) {
    uint8_t sum = 0;
    for (int i = 0; i < 11; i++) sum = (uint8_t)(((sum & 1) << 7) + (sum >> 1) + e[i]);
    return sum;
}

static bool FatReadDir(Fs* fs, const FsNode* dir, FsVisit visit, void* arg) {
    FatFs* f = (FatFs*) fs;
    if (!dir->isDir) return false;

    bool fixedRoot = f->type != 32 && dir->firstCluster == 0;
    uint32_t chunkBytes = fixedRoot ? f->rootSectors * f->bps : f->clusterBytes;
    uint8_t* buf = MEM_Malloc(chunkBytes);
    if (!buf) return false;

    static const uint8_t lfnPos[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};
    uint16_t lfn[LFN_MAX_CHARS + 12];
    uint8_t  lfnSum = 0;
    bool     haveLfn = false;

    uint32_t cluster = dir->firstCluster;
    bool ok = true, stop = false;

    for (uint32_t guard = 0; !stop && guard <= f->clusterCount; guard++) {
        uint64_t lba;
        if (fixedRoot)                      lba = f->rootStart;
        else if (ValidCluster(f, cluster))  lba = ClusterLba(f, cluster);
        else                                break;
        if (!ReadSectors(f, lba, chunkBytes / f->bps, buf)) { ok = false; break; }

        for (uint32_t off = 0; off < chunkBytes && !stop; off += 32) {
            const uint8_t* e = buf + off;
            if (e[0] == 0x00) { stop = true; break; }
            if (e[0] == 0xE5) { haveLfn = false; continue; }

            uint8_t attr = e[11];
            if (attr == ATTR_LFN) {
                uint32_t seq = e[0] & 0x1F;
                if (seq == 0 || seq > 20) { haveLfn = false; continue; }
                if (e[0] & 0x40) {
                    MEM_Set(lfn, 0, sizeof(lfn));
                    lfnSum = e[13];
                    haveLfn = true;
                } else if (!haveLfn || e[13] != lfnSum) {
                    haveLfn = false;
                    continue;
                }
                for (uint32_t i = 0; i < 13; i++)
                    lfn[(seq - 1) * 13 + i] = Le16(e + lfnPos[i]);
                continue;
            }
            if (attr & ATTR_VOLUME) { haveLfn = false; continue; }

            FsNode n;
            if (haveLfn && ShortSum(e) == lfnSum) {
                size_t len = 0;
                while (len < LFN_MAX_CHARS && lfn[len] != 0 && lfn[len] != 0xFFFF) len++;
                Utf16ToUtf8(lfn, len, n.name, sizeof(n.name));
            } else {
                ShortName(e, n.name);
            }
            haveLfn = false;

            if (n.name[0] == '.' && (n.name[1] == 0 || (n.name[1] == '.' && n.name[2] == 0))) continue;

            n.isDir        = (attr & ATTR_DIR) != 0;
            n.contiguous   = false;
            n.size         = n.isDir ? 0 : Le32(e + 28);
            n.firstCluster = Le16(e + 26);
            if (f->type == 32) n.firstCluster |= (uint32_t) Le16(e + 20) << 16;

            if (!visit(&n, arg)) stop = true;
        }

        if (fixedRoot || stop) break;
        if (!NextCluster(f, &cluster)) break;
    }

    MEM_Free(buf);
    return ok;
}

static int64_t FatRead(Fs* fs, const FsNode* file, uint64_t offset, void* out, uint64_t len) {
    FatFs* f = (FatFs*) fs;
    if (file->isDir) return -1;
    if (offset >= file->size) return 0;
    if (len > file->size - offset) len = file->size - offset;

    uint8_t* cbuf = MEM_Malloc(f->clusterBytes);
    if (!cbuf) return -1;

    uint32_t cluster = file->firstCluster;
    uint64_t skip = offset / f->clusterBytes;
    uint32_t inOff = (uint32_t)(offset % f->clusterBytes);
    uint64_t done = 0;
    bool ok = ValidCluster(f, cluster);

    for (uint64_t i = 0; ok && i < skip; i++) ok = NextCluster(f, &cluster);

    while (ok && done < len) {
        if (!ReadSectors(f, ClusterLba(f, cluster), f->spc, cbuf)) { ok = false; break; }
        uint64_t n = f->clusterBytes - inOff;
        if (n > len - done) n = len - done;
        MEM_Copy((uint8_t*) out + done, cbuf + inOff, n);
        done += n;
        inOff = 0;
        if (done < len) ok = NextCluster(f, &cluster);
    }

    MEM_Free(cbuf);
    return (done > 0 || ok) ? (int64_t) done : -1;
}

static void FatUnmount(Fs* fs) {
    FatFs* f = (FatFs*) fs;
    MEM_Free(f->fatCache);
    MEM_Free(f);
}

bool FAT_Mount(BlockDev* dev, Fs** out) {
    if (dev->sectorSize < 512) return false;
    uint8_t* b = MEM_Malloc(dev->sectorSize);
    if (!b) return false;
    if (!Block_Read(dev, 0, 1, b)) { MEM_Free(b); return false; }

    uint32_t bps         = Le16(b + 11);
    uint32_t spc         = b[13];
    uint32_t reserved    = Le16(b + 14);
    uint32_t nfats       = b[16];
    uint32_t rootEntries = Le16(b + 17);
    uint32_t fatSz16     = Le16(b + 22);
    uint32_t total       = Le16(b + 19) ? Le16(b + 19) : Le32(b + 32);
    uint32_t fatSz       = fatSz16 ? fatSz16 : Le32(b + 36);
    uint32_t rootCluster = Le32(b + 44);
    bool     sig         = b[510] == 0x55 && b[511] == 0xAA;
    MEM_Free(b);

    if (!sig || bps != dev->sectorSize) return false;
    if (spc == 0 || (spc & (spc - 1)) || reserved == 0 || nfats == 0 || fatSz == 0 || total == 0) return false;

    uint32_t rootSectors = (rootEntries * 32 + bps - 1) / bps;
    uint64_t meta = (uint64_t) reserved + (uint64_t) nfats * fatSz + rootSectors;
    if (meta >= total) return false;

    uint32_t clusters = (uint32_t)((total - meta) / spc);
    uint32_t type = clusters < 4085 ? 12 : clusters < 65525 ? 16 : 32;
    if (type == 32 && (rootEntries != 0 || fatSz16 != 0 || rootCluster < 2)) return false;
    if (type != 32 && rootEntries == 0) return false;

    FatFs* f = MEM_Malloc(sizeof(FatFs));
    if (!f) return false;
    MEM_Set(f, 0, sizeof(FatFs));
    f->fatCache = MEM_Malloc(2 * bps);
    if (!f->fatCache) { MEM_Free(f); return false; }

    f->type         = type;
    f->bps          = bps;
    f->spc          = spc;
    f->clusterBytes = bps * spc;
    f->fatStart     = reserved;
    f->rootStart    = reserved + nfats * fatSz;
    f->rootSectors  = rootSectors;
    f->dataStart    = f->rootStart + rootSectors;
    f->clusterCount = clusters;
    f->fatCacheLba  = 0xFFFFFFFFu;

    f->base.typeName     = type == 12 ? "FAT12" : type == 16 ? "FAT16" : "FAT32";
    f->base.dev          = dev;
    f->base.readDir      = FatReadDir;
    f->base.read         = FatRead;
    f->base.unmount      = FatUnmount;
    f->base.root.isDir        = true;
    f->base.root.firstCluster = type == 32 ? rootCluster : 0;

    *out = &f->base;
    return true;
}
