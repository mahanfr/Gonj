#include "vfs.h"
#include "../filesystems/exfat.h"
#include "../filesystems/fat.h"
#include "../memory.h"
#include "../utils/str.h"

typedef struct {
    bool used;
    char name[VFS_NAME_MAX + 1];
    Fs*  fs;
} Mount;

static Mount g_mounts[VFS_MAX_MOUNTS];

static bool ValidMountName(const char* n) {
    size_t len = Str_Len(n);
    if (len == 0 || len > VFS_NAME_MAX) return false;
    for (size_t i = 0; i < len; i++) {
        char c = n[i];
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                  c == '_' || c == '-';
        if (!ok) return false;
    }
    return true;
}

static Mount* FindMount(const char* name) {
    for (int i = 0; i < VFS_MAX_MOUNTS; i++)
        if (g_mounts[i].used && Str_Cmp(g_mounts[i].name, name) == 0) return &g_mounts[i];
    return NULL;
}

VFSStatus VFS_Mount(BlockDev* dev, const char* name) {
    if (!ValidMountName(name)) return VFS_ERR_NAME;
    if (FindMount(name) || VFS_MountNameFor(dev)) return VFS_ERR_IN_USE;

    Mount* slot = NULL;
    for (int i = 0; i < VFS_MAX_MOUNTS; i++)
        if (!g_mounts[i].used) { slot = &g_mounts[i]; break; }
    if (!slot) return VFS_ERR_FULL;

    Fs* fs = NULL;
    if (!EXFAT_Mount(dev, &fs) && !FAT_Mount(dev, &fs)) return VFS_ERR_NO_FS;

    slot->used = true;
    Str_Copy(slot->name, name, sizeof(slot->name));
    slot->fs = fs;
    return VFS_OK;
}

VFSStatus VFS_Unmount(const char* name) {
    Mount* m = FindMount(name);
    if (!m) return VFS_ERR_NOT_FOUND;
    m->fs->unmount(m->fs);
    m->used = false;
    m->fs = NULL;
    return VFS_OK;
}

const char* VFS_StatusString(VFSStatus st) {
    switch (st) {
        case VFS_OK:            return "ok";
        case VFS_ERR_NAME:      return "invalid mount name (letters, digits, '-' and '_', max 15)";
        case VFS_ERR_IN_USE:    return "mount name or device already in use";
        case VFS_ERR_FULL:      return "too many mounts";
        case VFS_ERR_NO_FS:     return "no supported filesystem (exFAT/FAT12/16/32) or read error";
        case VFS_ERR_NOT_FOUND: return "not mounted";
    }
    return "error";
}

bool VFS_GetMount(uint32_t slot, VFSMountInfo* out) {
    if (slot >= VFS_MAX_MOUNTS || !g_mounts[slot].used) return false;
    out->name   = g_mounts[slot].name;
    out->fsType = g_mounts[slot].fs->typeName;
    out->dev    = g_mounts[slot].fs->dev->name;
    return true;
}

const char* VFS_MountNameFor(const BlockDev* dev) {
    for (int i = 0; i < VFS_MAX_MOUNTS; i++)
        if (g_mounts[i].used && g_mounts[i].fs->dev == dev) return g_mounts[i].name;
    return NULL;
}

// "usb:/a/b" -> returns "/a/b" and copies "usb" to mount. NULL if there is no "name:" prefix.
static const char* SplitMount(const char* s, char* mount) {
    size_t i = 0;
    while (s[i] && s[i] != '/' && s[i] != ':') i++;
    if (s[i] != ':' || i == 0 || i > VFS_NAME_MAX) return NULL;
    MEM_Copy(mount, s, i);
    mount[i] = 0;
    return s + i + 1;
}

bool VFS_Normalize(const char* cwd, const char* path, char* out, size_t cap) {
    char mount[VFS_NAME_MAX + 1];
    char work[VFS_PATH_MAX * 2];

    const char* rest = SplitMount(path, mount);
    if (!rest) {
        const char* base = SplitMount(cwd, mount);
        if (!base) return false;
        if (path[0] == '/') {
            rest = path;
        } else {
            if (Str_Len(base) + 1 + Str_Len(path) >= sizeof(work)) return false;
            Str_Copy(work, base, sizeof(work));
            size_t n = Str_Len(work);
            work[n++] = '/';
            Str_Copy(work + n, path, sizeof(work) - n);
            rest = work;
        }
    }

    // "" (root) or "/a/b"
    char res[VFS_PATH_MAX];
    size_t n = 0;
    res[0] = 0;
    const char* s = rest;
    while (*s) {
        while (*s == '/') s++;
        if (!*s) break;
        const char* start = s;
        while (*s && *s != '/') s++;
        size_t len = (size_t)(s - start);

        if (len == 1 && start[0] == '.') continue;
        if (len == 2 && start[0] == '.' && start[1] == '.') {
            while (n && res[n - 1] != '/') n--;
            if (n) n--;
            res[n] = 0;
            continue;
        }
        if (n + 1 + len >= sizeof(res)) return false;
        res[n++] = '/';
        MEM_Copy(res + n, start, len);
        n += len;
        res[n] = 0;
    }

    size_t ml = Str_Len(mount);
    const char* tail = n ? res : "/";
    size_t tl = Str_Len(tail);
    if (ml + 1 + tl + 1 > cap) return false;
    MEM_Copy(out, mount, ml);
    out[ml] = ':';
    MEM_Copy(out + ml + 1, tail, tl + 1);
    return true;
}

typedef struct {
    const char* name;
    FsNode      node;
    bool        found;
} FindCtx;

static bool FindVisit(const FsNode* n, void* arg) {
    FindCtx* c = (FindCtx*) arg;
    if (Str_CaseCmp(n->name, c->name) != 0) return true;
    c->node = *n;
    c->found = true;
    return false;
}

bool VFS_Lookup(const char* absPath, Fs** fsOut, FsNode* nodeOut) {
    char mount[VFS_NAME_MAX + 1];
    const char* rest = SplitMount(absPath, mount);
    if (!rest) return false;
    Mount* m = FindMount(mount);
    if (!m) return false;

    FsNode cur = m->fs->root;
    const char* s = rest;
    while (*s) {
        while (*s == '/') s++;
        if (!*s) break;

        char comp[FS_NAME_MAX];
        size_t len = 0;
        while (*s && *s != '/') {
            if (len + 1 >= sizeof(comp)) return false;
            comp[len++] = *s++;
        }
        comp[len] = 0;

        if (!cur.isDir) return false;
        FindCtx ctx;
        ctx.name = comp;
        ctx.found = false;
        if (!m->fs->readDir(m->fs, &cur, FindVisit, &ctx) || !ctx.found) return false;
        cur = ctx.node;
    }

    *fsOut = m->fs;
    *nodeOut = cur;
    return true;
}
