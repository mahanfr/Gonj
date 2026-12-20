#include "exfat.h"
#include "../memory.h"
#include "../memory/heap.h"
#include "../utils/bytes.h"
#include "../utils/str.h"

#define EX_ENTRY_FILE      0x85
#define EX_ENTRY_STREAM    0xC0
#define EX_ENTRY_NAME      0xC1
#define EX_ATTR_DIR        0x10
#define EX_FLAG_NOFATCHAIN 0x02

typedef struct {
    Fs       base;
    uint32_t bps, spc, clusterBytes;
    uint32_t fatStart, heapStart, clusterCount, rootCluster;
    uint8_t* fatCache;
    uint32_t fatCacheLba;
} ExFat;

static bool ExValid(const ExFat* x, uint32_t c) { return c >= 2 && c < x->clusterCount + 2; }

static bool ExReadSectors(ExFat* x, uint64_t lba, uint32_t count, void* buf) {
    return Block_Read(x->base.dev, lba, count, buf);
}

static uint64_t ExClusterLba(const ExFat* x, uint32_t cluster) {
    return (uint64_t) x->heapStart + (uint64_t)(cluster - 2) * x->spc;
}

// Next cluster of a file/directory. Files flagged NoFatChain are contiguous,
// everything else follows the FAT.
static bool ExNext(ExFat* x, uint32_t* cluster, bool contiguous) {
    if (contiguous) {
        (*cluster)++;
        return ExValid(x, *cluster);
    }
    uint32_t off = *cluster * 4;
    uint32_t sector = x->fatStart + off / x->bps;
    if (x->fatCacheLba != sector) {
        if (!ExReadSectors(x, sector, 1, x->fatCache)) return false;
        x->fatCacheLba = sector;
    }
    uint32_t next = Le32(x->fatCache + off % x->bps);
    if (!ExValid(x, next)) return false;
    *cluster = next;
    return true;
}

// Streams 32-byte directory entries across clusters.
typedef struct {
    ExFat*   x;
    uint32_t cluster;
    bool     contiguous;
    uint64_t left;
    uint32_t off;
    uint8_t* buf;
    bool     loaded;
} ExIter;

static const uint8_t* ExIterNext(ExIter* it) {
    ExFat* x = it->x;
    if (!it->loaded || it->off >= x->clusterBytes) {
        if (it->loaded) {
            if (it->left <= 1) return NULL;
            it->left--;
            if (!ExNext(x, &it->cluster, it->contiguous)) return NULL;
        } else if (it->left == 0) {
            return NULL;
        }
        if (!ExValid(x, it->cluster)) return NULL;
        if (!ExReadSectors(x, ExClusterLba(x, it->cluster), x->spc, it->buf)) return NULL;
        it->loaded = true;
        it->off = 0;
    }
    const uint8_t* e = it->buf + it->off;
    it->off += 32;
    return e;
}

static bool ExReadDir(Fs* fs, const FsNode* dir, FsVisit visit, void* arg) {
    ExFat* x = (ExFat*) fs;
    if (!dir->isDir) return false;

    uint8_t* buf = MEM_Malloc(x->clusterBytes);
    if (!buf) return false;

    ExIter it;
    it.x          = x;
    it.cluster    = dir->firstCluster;
    it.contiguous = dir->contiguous;
    it.left       = dir->contiguous ? (dir->size + x->clusterBytes - 1) / x->clusterBytes
                                    : (uint64_t) x->clusterCount + 1;
    it.off        = 0;
    it.buf        = buf;
    it.loaded     = false;

    uint16_t name16[256];
    bool stop = false;

    while (!stop) {
        const uint8_t* e = ExIterNext(&it);
        // end of directory (or I/O error)
        if (!e || e[0] == 0x00) break;
        // bitmap, upcase, label, deleted, ...
        if (e[0] != EX_ENTRY_FILE) continue;

        // copy what we need now: the secondary entries may reload the buffer
        uint32_t secondary = e[1];
        uint16_t attr = Le16(e + 4);
        if (secondary < 2 || secondary > 18) continue;

        uint8_t  flags = 0, nameLen = 0;
        uint32_t got = 0, first = 0;
        uint64_t validLen = 0, dataLen = 0;
        bool haveStream = false, broken = false;

        for (uint32_t i = 0; i < secondary; i++) {
            const uint8_t* s = ExIterNext(&it);
            if (!s) { broken = true; break; }
            if (s[0] == EX_ENTRY_STREAM) {
                flags    = s[1];
                nameLen  = s[3];
                validLen = Le64(s + 8);
                first    = Le32(s + 20);
                dataLen  = Le64(s + 24);
                haveStream = true;
            } else if (s[0] == EX_ENTRY_NAME) {
                for (uint32_t j = 0; j < 15 && got < nameLen; j++)
                    name16[got++] = Le16(s + 2 + 2 * j);
            }
        }
        if (broken) break;
        if (!haveStream || nameLen == 0) continue;

        FsNode n;
        Utf16ToUtf8(name16, got, n.name, sizeof(n.name));
        n.isDir        = (attr & EX_ATTR_DIR) != 0;
        n.contiguous   = (flags & EX_FLAG_NOFATCHAIN) != 0;
        n.size         = n.isDir ? dataLen : validLen;
        n.firstCluster = first;
        if (!visit(&n, arg)) stop = true;
    }

    MEM_Free(buf);
    return true;
}

static int64_t ExRead(Fs* fs, const FsNode* file, uint64_t offset, void* out, uint64_t len) {
    ExFat* x = (ExFat*) fs;
    if (file->isDir) return -1;
    if (offset >= file->size) return 0;
    if (len > file->size - offset) len = file->size - offset;

    uint8_t* cbuf = MEM_Malloc(x->clusterBytes);
    if (!cbuf) return -1;

    uint32_t cluster = file->firstCluster;
    uint64_t skip = offset / x->clusterBytes;
    uint32_t inOff = (uint32_t)(offset % x->clusterBytes);
    uint64_t done = 0;
    bool ok = ExValid(x, cluster);

    if (ok && file->contiguous) {
        cluster += (uint32_t) skip;
        ok = ExValid(x, cluster);
    } else {
        for (uint64_t i = 0; ok && i < skip; i++) ok = ExNext(x, &cluster, false);
    }

    while (ok && done < len) {
        if (!ExReadSectors(x, ExClusterLba(x, cluster), x->spc, cbuf)) { ok = false; break; }
        uint64_t n = x->clusterBytes - inOff;
        if (n > len - done) n = len - done;
        MEM_Copy((uint8_t*) out + done, cbuf + inOff, n);
        done += n;
        inOff = 0;
        if (done < len) ok = ExNext(x, &cluster, file->contiguous);
    }

    MEM_Free(cbuf);
    return (done > 0 || ok) ? (int64_t) done : -1;
}

static void ExUnmount(Fs* fs) {
    ExFat* x = (ExFat*) fs;
    MEM_Free(x->fatCache);
    MEM_Free(x);
}

bool EXFAT_Mount(BlockDev* dev, Fs** out) {
    if (dev->sectorSize < 512) return false;
    uint8_t* b = MEM_Malloc(dev->sectorSize);
    if (!b) return false;
    if (!Block_Read(dev, 0, 1, b) || memcmp(b + 3, "EXFAT   ", 8) != 0 ||
            b[510] != 0x55 || b[511] != 0xAA) {
        MEM_Free(b);
        return false;
    }

    uint32_t fatStart     = Le32(b + 80);
    uint32_t heapStart    = Le32(b + 88);
    uint32_t clusterCount = Le32(b + 92);
    uint32_t rootCluster  = Le32(b + 96);
    uint16_t revision     = Le16(b + 104);
    uint32_t shiftBps     = b[108];
    uint32_t shiftSpc     = b[109];
    MEM_Free(b);

    if (shiftBps < 9 || shiftBps > 12 || (1u << shiftBps) != dev->sectorSize) return false;
    if (shiftSpc > 25 - shiftBps) return false;
    if ((revision >> 8) != 1) return false;
    if (clusterCount == 0 || rootCluster < 2 || rootCluster >= clusterCount + 2) return false;

    uint32_t clusterBytes = 1u << (shiftBps + shiftSpc);
    if (clusterBytes > (4u << 20)) return false;        // we buffer one cluster at a time

    ExFat* x = MEM_Malloc(sizeof(ExFat));
    if (!x) return false;
    MEM_Set(x, 0, sizeof(ExFat));
    x->fatCache = MEM_Malloc(dev->sectorSize);
    if (!x->fatCache) { MEM_Free(x); return false; }

    x->bps          = dev->sectorSize;
    x->spc          = 1u << shiftSpc;
    x->clusterBytes = clusterBytes;
    x->fatStart     = fatStart;
    x->heapStart    = heapStart;
    x->clusterCount = clusterCount;
    x->rootCluster  = rootCluster;
    x->fatCacheLba  = 0xFFFFFFFFu;

    x->base.typeName          = "exFAT";
    x->base.dev               = dev;
    x->base.readDir           = ExReadDir;
    x->base.read              = ExRead;
    x->base.unmount           = ExUnmount;
    x->base.root.isDir        = true;
    x->base.root.firstCluster = rootCluster;

    *out = &x->base;
    return true;
}
