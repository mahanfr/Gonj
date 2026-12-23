#include "../gonj.h"
#include "../gonj_ipc.h"
#include "../lib/proto/block.h"
#include "../lib/proto/fs.h"
#include "../lib/fs/block.h"
#include "../lib/fs/vfs.h"
#include <stdarg.h>

// Handles: 0 send side of the block endpoint, 1 receive side of this server's endpoint.
// The block, FAT/exFAT and VFS code is the kernel's own, built unchanged for user space.
#define H_BLK 0
#define H_FS  1
#define BLK_BUF_BYTES 65536

static uint8_t* g_blkBuf;
static char     g_cwd[VFS_PATH_MAX];       // "" until something is mounted
static char*    g_buf;
static uint64_t g_bufSize;
static size_t   g_n;

// ---- answer text
static void out(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void out(const char* fmt, ...) {
    if (!g_buf || g_n + 1 >= g_bufSize) return;
    va_list ap;
    va_start(ap, fmt);
    int r = vsnprintf(g_buf + g_n, g_bufSize - g_n, fmt, ap);
    va_end(ap);
    size_t room = g_bufSize - g_n - 1;
    if (r > 0) g_n += (size_t) r < room ? (size_t) r : room;
}

// ---- block device behind the block protocol
static bool BlkRead(BlockDev* dev, uint64_t lba, uint32_t count, void* buf) {
    (void) dev;
    uint8_t* o = buf;
    while (count) {
        uint32_t n = count > BLK_BUF_BYTES / 512 ? BLK_BUF_BYTES / 512 : count;
        gonj_msg m = { .label = BLK_READ, .data = { lba, n, 0 }, .handle = HANDLE_NONE };
        if (gonj_call(H_BLK, &m) < 0 || (int64_t) m.data[0] != BLK_OK) return false;
        memcpy(o, g_blkBuf, (size_t) n * 512);
        o += (size_t) n * 512; lba += n; count -= n;
    }
    return true;
}

static int SetupBlock(void) {
    int shm = (int) gonj_shm_create(BLK_BUF_BYTES);
    g_blkBuf = gonj_shm_map(shm);
    if (shm < 0 || !g_blkBuf) { gonj_log("fsd: no shared memory"); return -1; }

    gonj_msg m = { .label = BLK_SETBUF, .data = { BLK_BUF_BYTES }, .handle = (uint32_t) shm };
    int64_t r = gonj_call(H_BLK, &m);
    if (r < 0 || m.data[0] != 0) { gonj_logf("fsd: no block device (%lld)", (long long) r); return -1; }

    m = (gonj_msg){ .label = BLK_INFO, .handle = HANDLE_NONE };
    r = gonj_call(H_BLK, &m);
    if (r < 0 || m.data[0] != 0 || m.data[2] != 512) { gonj_log("fsd: unusable block device"); return -1; }

    BlockDev* disk = Block_Add("sata0", 512, m.data[1], BlkRead, NULL);
    if (!disk) return -1;
    Block_ScanPartitions(disk);
    return 0;
}

// ---- mounts
static void SetCwdToFirstMount(void) {
    g_cwd[0] = 0;
    VFSMountInfo mi;
    for (uint32_t i = 0; i < VFS_MAX_MOUNTS; i++)
        if (VFS_GetMount(i, &mi)) { snprintf(g_cwd, sizeof(g_cwd), "%s:/", mi.name); return; }
}

static void AutoMount(void) {
    for (uint32_t i = 0; i < Block_Count(); i++) {
        BlockDev* d = Block_Get(i);
        if (VFS_Mount(d, d->name) == VFS_OK) gonj_logf("fsd: mounted %s", d->name);
    }
    SetCwdToFirstMount();
}

static bool Resolve(const char* cmd, const char* path, Fs** fs, FsNode* node) {
    char abs[VFS_PATH_MAX];
    if (!VFS_Normalize(g_cwd, path, abs, sizeof(abs))) {
        out("%s: bad path '%s' (is anything mounted?)\n", cmd, path);
        return false;
    }
    if (!VFS_Lookup(abs, fs, node)) {
        out("%s: '%s': no such file or directory\n", cmd, path);
        return false;
    }
    return true;
}

// ---- operations. arg is a private copy of what the client put in the buffer.
static int64_t OpLsblk(void) {
    out("NAME        SIZE       MOUNTED AS\n");
    for (uint32_t i = 0; i < Block_Count(); i++) {
        BlockDev* d = Block_Get(i);
        const char* m = VFS_MountNameFor(d);
        out("%-10s  %5llu MiB  %s\n", d->name, (unsigned long long)((d->sectorCount * d->sectorSize) >> 20), m ? m : "-");
    }
    return FS_OK;
}

static int64_t OpMounts(void) {
    bool any = false;
    VFSMountInfo mi;
    for (uint32_t i = 0; i < VFS_MAX_MOUNTS; i++) {
        if (!VFS_GetMount(i, &mi)) continue;
        out("%s:/  %s  (%s)\n", mi.name, mi.dev, mi.fsType);
        any = true;
    }
    if (!any) out("nothing mounted. usage: mount <device> [name]   (see lsblk)\n");
    return FS_OK;
}

static int64_t OpMount(char* arg) {
    char* dev = arg;
    while (*dev == ' ') dev++;
    char* name = dev;
    while (*name && *name != ' ') name++;
    if (*name) { *name++ = 0; while (*name == ' ') name++; }
    if (!*dev) { out("usage: mount <device> [name]\n"); return FS_E_ARG; }

    BlockDev* d = Block_Find(dev);
    if (!d) { out("mount: no such device '%s' (see lsblk)\n", dev); return FS_E_FAIL; }
    if (!*name) name = d->name;
    VFSStatus st = VFS_Mount(d, name);
    if (st != VFS_OK) { out("mount: %s\n", VFS_StatusString(st)); return FS_E_FAIL; }

    out("mounted %s as %s:/\n", d->name, name);
    if (!g_cwd[0]) snprintf(g_cwd, sizeof(g_cwd), "%s:/", name);
    return FS_OK;
}

static int64_t OpUmount(char* arg) {
    while (*arg == ' ') arg++;
    if (!*arg) { out("usage: umount <name>\n"); return FS_E_ARG; }
    VFSStatus st = VFS_Unmount(arg);
    if (st != VFS_OK) { out("umount: %s\n", VFS_StatusString(st)); return FS_E_FAIL; }

    size_t n = strlen(arg);
    if (memcmp(g_cwd, arg, n) == 0 && g_cwd[n] == ':') SetCwdToFirstMount();
    out("unmounted %s\n", arg);
    return FS_OK;
}

static int64_t OpCd(const char* arg) {
    char abs[VFS_PATH_MAX];
    if (!*arg) arg = "/";
    if (!VFS_Normalize(g_cwd, arg, abs, sizeof(abs))) { out("cd: bad path '%s' (is anything mounted?)\n", arg); return FS_E_FAIL; }
    Fs* fs;
    FsNode node;
    if (!VFS_Lookup(abs, &fs, &node)) { out("cd: '%s': no such directory\n", arg); return FS_E_FAIL; }
    if (!node.isDir) { out("cd: '%s': not a directory\n", arg); return FS_E_FAIL; }
    str_copy(g_cwd, abs, sizeof(g_cwd));
    return FS_OK;
}

typedef struct { uint32_t count; bool full; } LsCtx;

static bool LsVisit(const FsNode* n, void* arg) {
    LsCtx* c = arg;
    if (g_n + 320 >= g_bufSize) { c->full = true; return false; }
    c->count++;
    if (n->isDir) out("  %10s  %s\n", "<DIR>", n->name);
    else          out("  %10llu  %s\n", (unsigned long long) n->size, n->name);
    return true;
}

static int64_t OpLs(const char* arg) {
    Fs* fs;
    FsNode node;
    if (!Resolve("ls", *arg ? arg : ".", &fs, &node)) return FS_E_FAIL;
    LsCtx ctx = { 0, false };
    if (!node.isDir) { LsVisit(&node, &ctx); return FS_OK; }
    if (!fs->readDir(fs, &node, LsVisit, &ctx)) { out("ls: read error\n"); return FS_E_IO; }
    if (ctx.full) out("  ... (listing cut off)\n");
    out("%u entries\n", ctx.count);
    return FS_OK;
}

static int64_t OpRead(const char* path, uint64_t off, uint64_t len, uint64_t* got) {
    Fs* fs;
    FsNode node;
    if (!Resolve("read", path, &fs, &node)) return FS_E_FAIL;
    if (node.isDir) { out("read: '%s' is a directory\n", path); return FS_E_FAIL; }
    if (len > g_bufSize) len = g_bufSize;
    int64_t n = fs->read(fs, &node, off, g_buf, len);
    if (n < 0) { g_n = 0; out("read: I/O error\n"); return FS_E_IO; }
    *got = (uint64_t) n;
    return FS_OK;
}

// ---- server loop
static void reply(int handle, gonj_msg* r, int64_t status, uint64_t length) {
    r->handle = HANDLE_NONE;
    r->data[0] = (uint64_t) status;
    r->data[1] = length;
    gonj_reply(handle, r);
}

int gonj_main(uint64_t arg) {
    (void) arg;
    if (SetupBlock() != 0) return 1;
    AutoMount();
    gonj_logf("fsd: ready, cwd '%s'", g_cwd);

    for (;;) {
        gonj_msg m;
        if (gonj_recv(H_FS, &m) < 0) return 1;
        if (m.reply == HANDLE_NONE) { if (m.handle != HANDLE_NONE) gonj_close((int) m.handle); continue; }
        int rh = (int) m.reply;
        gonj_msg r = {0};
        r.label = m.label;

        if (m.label == FS_SETBUF) {
            int64_t st = FS_E_ARG;
            if (m.handle != HANDLE_NONE) {
                char* mem = gonj_shm_map((int) m.handle);
                if (mem && m.data[0] >= 1024) {
                    if (g_buf) gonj_shm_unmap(g_buf);
                    g_buf = mem;
                    g_bufSize = m.data[0];
                    st = FS_OK;
                }
                gonj_close((int) m.handle);
            }
            reply(rh, &r, st, 0);
            continue;
        }
        if (!g_buf) { reply(rh, &r, FS_E_ARG, 0); continue; }

        // copy the argument out of the mailbox before the answer overwrites it
        char argbuf[VFS_PATH_MAX];
        size_t alen = 0;
        while (alen + 1 < sizeof(argbuf) && alen < g_bufSize && g_buf[alen]) { argbuf[alen] = g_buf[alen]; alen++; }
        argbuf[alen] = 0;
        g_n = 0;

        int64_t st = FS_E_ARG;
        uint64_t length = 0;
        bool text = true;
        switch (m.label) {
        case FS_LSBLK:  st = OpLsblk(); break;
        case FS_MOUNTS: st = OpMounts(); break;
        case FS_MOUNT:  st = OpMount(argbuf); break;
        case FS_UMOUNT: st = OpUmount(argbuf); break;
        case FS_PWD:    out("%s", g_cwd); st = FS_OK; break;
        case FS_CD:     st = OpCd(argbuf); break;
        case FS_LS:     st = OpLs(argbuf); break;
        case FS_READ:   st = OpRead(argbuf, m.data[0], m.data[1], &length); text = false; break;
        default:        out("fsd: unknown request %llu\n", (unsigned long long) m.label); break;
        }
        if (text) { g_buf[g_n] = 0; length = g_n; }
        else if (st != FS_OK) { g_buf[g_n] = 0; length = g_n; }
        reply(rh, &r, st, length);
    }
}
