#include "shell.h"
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include "../block/block.h"
#include "../filesystems/fs.h"
#include "../graphics/terminal.h"
#include "../input/input.h"
#include "../io/terminal.h"
#include "../memory/heap.h"
#include "../stb_sprintf.h"
#include "../usb/xhci.h"
#include "../utils/str.h"
#include "../vfs/vfs.h"

#define SHELL_ARGS_MAX 8

// "" until something is mounted
static char g_cwd[VFS_PATH_MAX];

// The framebuffer terminal clears the screen when it reaches the bottom, so long
// output stops every screenful and waits for a key.

static uint32_t g_row, g_col;
static bool     g_quit;

static void PagerReset(void) { g_row = 0; g_col = 0; g_quit = false; }

static char WaitKey(void) {
    for (;;) {
        USB_Poll();
        KeyEvent e;
        while (INPUT_Pop(INPUT_OWNER_TERMINAL, &e)) {
            char c = KEY_EVENT_CHAR(e);
            if (c) return c;
        }
        asm volatile("hlt");
    }
}

static void PagerMore(void) {
    static const char msg[] = "-- more (q quits) --";
    for (const char* p = msg; *p; p++) Term_PutChar(*p);
    char k = WaitKey();
    for (size_t i = 0; i < sizeof(msg) - 1; i++) Term_ClearChar();
    if (k == 'q' || k == 'Q') g_quit = true;
    g_row = 0;
}

static bool Out(char c) {
    if (g_quit) return false;
    TerminalChar(STD_OUT, c);
    if (c == '\n') { g_col = 0; g_row++; }
    else if (++g_col >= Term_GetScreenWidth() / 8 - 1) { g_col = 0; g_row++; }
    if (g_row >= Term_GetScreenHeight() / 16 - 3) PagerMore();
    return !g_quit;
}

static bool OutStr(const char* s) {
    while (*s) if (!Out(*s++)) return false;
    return true;
}

static bool OutF(const char* fmt, ...) {
    char buf[512];
    va_list va;
    va_start(va, fmt);
    stbsp_vsnprintf(buf, (int) sizeof(buf), fmt, va);
    va_end(va);
    return OutStr(buf);
}

static bool OutByte(uint8_t b) {
    if (b == '\n') return Out('\n');
    if (b == '\r') return true;
    if (b == '\t') return OutStr("    ");
    if (b >= 0x20 && b < 0x7F) return Out((char) b);
    return Out('.');
}

static void SetCwdToMount(const char* name) {
    stbsp_snprintf(g_cwd, (int) sizeof(g_cwd), "%s:/", name);
}

// Resolves a user path relative to the cwd.
static bool Resolve(const char* cmd, const char* path, Fs** fs, FsNode* node) {
    char abs[VFS_PATH_MAX];
    if (!VFS_Normalize(g_cwd, path, abs, sizeof(abs))) {
        print("%s: bad path '%s' (is anything mounted?)\n", cmd, path);
        return false;
    }
    if (!VFS_Lookup(abs, fs, node)) {
        print("%s: '%s': no such file or directory\n", cmd, path);
        return false;
    }
    return true;
}

static bool ParseNum(const char* s, uint64_t* out) {
    uint64_t v = 0;
    uint32_t base = 10;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { base = 16; s += 2; }
    if (!*s) return false;
    for (; *s; s++) {
        uint32_t d;
        if (*s >= '0' && *s <= '9')                    d = (uint32_t)(*s - '0');
        else if (base == 16 && *s >= 'a' && *s <= 'f') d = (uint32_t)(*s - 'a' + 10);
        else if (base == 16 && *s >= 'A' && *s <= 'F') d = (uint32_t)(*s - 'A' + 10);
        else return false;
        v = v * base + d;
    }
    *out = v;
    return true;
}

static void CmdHelp(int argc, char** argv);

static void CmdClear(int argc, char** argv) {
    (void) argc; (void) argv;
    Term_ClearBg();
    Term_ResetCursor();
}

static void CmdLsblk(int argc, char** argv) {
    (void) argc; (void) argv;
    print("NAME        SIZE       MOUNTED AS\n");
    for (uint32_t i = 0; i < Block_Count(); i++) {
        BlockDev* d = Block_Get(i);
        const char* m = VFS_MountNameFor(d);
        if (d->sectorCount)
            print("%-10s  %5llu MiB  %s\n", d->name,
                  (unsigned long long)((d->sectorCount * d->sectorSize) >> 20), m ? m : "-");
        else
            print("%-10s  %9s  %s\n", d->name, "?", m ? m : "-");
    }
}

static void CmdMount(int argc, char** argv) {
    if (argc == 1) {
        bool any = false;
        VFSMountInfo mi;
        for (uint32_t i = 0; i < VFS_MAX_MOUNTS; i++) {
            if (!VFS_GetMount(i, &mi)) continue;
            print("%s:/  %s  (%s)\n", mi.name, mi.dev, mi.fsType);
            any = true;
        }
        if (!any) print("nothing mounted. usage: mount <device> [name]   (see lsblk)\n");
        return;
    }
    BlockDev* dev = Block_Find(argv[1]);
    if (!dev) { print("mount: no such device '%s' (see lsblk)\n", argv[1]); return; }

    const char* name = argc > 2 ? argv[2] : dev->name;
    VFSStatus st = VFS_Mount(dev, name);
    if (st != VFS_OK) { print("mount: %s\n", VFS_StatusString(st)); return; }

    VFSMountInfo mi;
    for (uint32_t i = 0; i < VFS_MAX_MOUNTS; i++)
        if (VFS_GetMount(i, &mi) && Str_Cmp(mi.name, name) == 0)
            print("mounted %s as %s:/ (%s)\n", dev->name, mi.name, mi.fsType);
    if (!g_cwd[0]) SetCwdToMount(name);
}

static void CmdUmount(int argc, char** argv) {
    if (argc < 2) { print("usage: umount <name>\n"); return; }
    VFSStatus st = VFS_Unmount(argv[1]);
    if (st != VFS_OK) { print("umount: %s\n", VFS_StatusString(st)); return; }

    size_t n = Str_Len(argv[1]);
    bool inside = true;
    for (size_t i = 0; i < n; i++) if (g_cwd[i] != argv[1][i]) inside = false;
    if (inside && g_cwd[n] == ':') {
        g_cwd[0] = 0;
        VFSMountInfo mi;
        for (uint32_t i = 0; i < VFS_MAX_MOUNTS; i++)
            if (VFS_GetMount(i, &mi)) { SetCwdToMount(mi.name); break; }
    }
}

static void CmdPwd(int argc, char** argv) {
    (void) argc; (void) argv;
    print("%s\n", g_cwd[0] ? g_cwd : "(nothing mounted)");
}

static void CmdCd(int argc, char** argv) {
    const char* target = argc > 1 ? argv[1] : "/";
    char abs[VFS_PATH_MAX];
    if (!VFS_Normalize(g_cwd, target, abs, sizeof(abs))) {
        print("cd: bad path '%s' (is anything mounted?)\n", target);
        return;
    }
    Fs* fs;
    FsNode node;
    if (!VFS_Lookup(abs, &fs, &node)) { print("cd: '%s': no such directory\n", target); return; }
    if (!node.isDir) { print("cd: '%s': not a directory\n", target); return; }
    Str_Copy(g_cwd, abs, sizeof(g_cwd));
}

typedef struct { uint32_t count; } LsCtx;

static bool LsVisit(const FsNode* n, void* arg) {
    ((LsCtx*) arg)->count++;
    if (n->isDir) return OutF("  %10s  %s\n", "<DIR>", n->name);
    return OutF("  %10llu  %s\n", (unsigned long long) n->size, n->name);
}

static void CmdLs(int argc, char** argv) {
    Fs* fs;
    FsNode node;
    if (!Resolve("ls", argc > 1 ? argv[1] : ".", &fs, &node)) return;

    PagerReset();
    LsCtx ctx = {0};
    if (!node.isDir) { LsVisit(&node, &ctx); return; }
    if (!fs->readDir(fs, &node, LsVisit, &ctx)) { print("ls: read error\n"); return; }
    if (!g_quit) OutF("%u entries\n", ctx.count);
}

static void CmdCat(int argc, char** argv) {
    if (argc < 2) { print("usage: cat <file>\n"); return; }
    Fs* fs;
    FsNode node;
    if (!Resolve("cat", argv[1], &fs, &node)) return;
    if (node.isDir) { print("cat: '%s' is a directory\n", argv[1]); return; }

    enum { CHUNK = 4096 };
    uint8_t* buf = MEM_Malloc(CHUNK);
    if (!buf) { print("cat: out of memory\n"); return; }

    PagerReset();
    uint64_t off = 0;
    bool stop = false;
    while (!stop) {
        int64_t n = fs->read(fs, &node, off, buf, CHUNK);
        if (n < 0) { OutStr("\ncat: read error\n"); break; }
        if (n == 0) break;
        for (int64_t i = 0; i < n && !stop; i++) stop = !OutByte(buf[i]);
        off += (uint64_t) n;
    }
    if (!g_quit && g_col != 0) Out('\n');
    MEM_Free(buf);
}

static void CmdHexdump(int argc, char** argv) {
    if (argc < 2) { print("usage: hexdump <file> [offset]\n"); return; }
    uint64_t off = 0;
    if (argc > 2 && !ParseNum(argv[2], &off)) { print("hexdump: bad offset '%s'\n", argv[2]); return; }

    Fs* fs;
    FsNode node;
    if (!Resolve("hexdump", argv[1], &fs, &node)) return;
    if (node.isDir) { print("hexdump: '%s' is a directory\n", argv[1]); return; }

    uint8_t buf[256];
    int64_t n = fs->read(fs, &node, off, buf, sizeof(buf));
    if (n < 0) { print("hexdump: read error\n"); return; }

    PagerReset();
    for (int64_t i = 0; i < n; i += 16) {
        char line[96];
        int p = stbsp_snprintf(line, (int) sizeof(line), "%08llX  ", (unsigned long long)(off + (uint64_t) i));
        for (int j = 0; j < 16; j++) {
            if (i + j < n) p += stbsp_snprintf(line + p, (int) sizeof(line) - p, "%02X ", buf[i + j]);
            else           p += stbsp_snprintf(line + p, (int) sizeof(line) - p, "   ");
        }
        line[p++] = '|';
        for (int j = 0; j < 16 && i + j < n; j++) {
            uint8_t c = buf[i + j];
            line[p++] = (c >= 0x20 && c < 0x7F) ? (char) c : '.';
        }
        line[p++] = '|';
        line[p++] = '\n';
        line[p] = 0;
        if (!OutStr(line)) break;
    }
    if (n == 0) print("(end of file)\n");
}

typedef struct {
    const char* name;
    void (*fn)(int argc, char** argv);
    const char* help;
} Command;

static const Command g_commands[] = {
    {"help",    CmdHelp,    "list commands"},
    {"clear",   CmdClear,   "clear the screen"},
    {"lsblk",   CmdLsblk,   "list disks and partitions"},
    {"mount",   CmdMount,   "mount <device> [name]   (no args: list mounts)"},
    {"umount",  CmdUmount,  "umount <name>"},
    {"pwd",     CmdPwd,     "print the working directory"},
    {"cd",      CmdCd,      "cd [path]   (name:/dir also switches mounts)"},
    {"ls",      CmdLs,      "ls [path]"},
    {"cat",     CmdCat,     "cat <file>"},
    {"hexdump", CmdHexdump, "hexdump <file> [offset]   (256 bytes)"},
};

#define COMMAND_COUNT (sizeof(g_commands) / sizeof(g_commands[0]))

static void CmdHelp(int argc, char** argv) {
    (void) argc; (void) argv;
    for (size_t i = 0; i < COMMAND_COUNT; i++)
        print("  %-8s %s\n", g_commands[i].name, g_commands[i].help);
}

static int Tokenize(char* line, char** argv, int max) {
    int argc = 0;
    char* p = line;
    while (*p) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p || argc == max) break;
        if (*p == '"') {
            argv[argc++] = ++p;
            while (*p && *p != '"') p++;
        } else {
            argv[argc++] = p;
            while (*p && *p != ' ' && *p != '\t') p++;
        }
        if (*p) *p++ = 0;
    }
    return argc;
}

void Shell_Prompt(void) {
    if (g_cwd[0]) print("%s> ", g_cwd);
    else          print("$> ");
}

void Shell_Run(char* line) {
    char* argv[SHELL_ARGS_MAX];
    int argc = Tokenize(line, argv, SHELL_ARGS_MAX);
    if (argc == 0) return;

    for (size_t i = 0; i < COMMAND_COUNT; i++) {
        if (Str_Cmp(argv[0], g_commands[i].name) == 0) {
            g_commands[i].fn(argc, argv);
            return;
        }
    }
    print("%s: command not found (try help)\n", argv[0]);
}
