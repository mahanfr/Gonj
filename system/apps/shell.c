#include "../gonj_ipc.h"
#include "../lib/proto/term.h"
#include "../lib/proto/fs.h"
#include "../lib/proto/process.h"
#include "../lib/proc/load.h"
#include "../lib/proc/elf.h"
#include <stdarg.h>

// Handles: 0 terminal server (send side), 1 file system server (send side).
#define H_TERM    0
#define H_FS      1
#define H_SPAWNER 2
#define H_NET     3
#define BUF_BYTES 65536
#define LINE_MAX  256
#define ARGS_MAX  8
#define EV_EXIT   1
#define EV_BREAK  2

static char*    g_shared;                   // mailbox shared with the file system server
static uint64_t g_len;                      // length of the last answer
static uint32_t g_cols = 80, g_rows = 24;
static uint32_t g_row, g_col;
static int      g_quit;
static char     g_out[1024];
static size_t   g_outn;
static char*    g_tbuf;                     // mailbox shared with the terminal server
static int      g_tshm;
static int      g_events;

static void flush(void) {
    if (g_outn && g_tbuf) {
        memcpy(g_tbuf, g_out, g_outn);
        gonj_msg m = { .label = TERM_WRITE, .data = { g_outn }, .handle = HANDLE_NONE };
        gonj_call(H_TERM, &m);
    }
    g_outn = 0;
}

static void raw(char c) {
    if (g_outn == sizeof(g_out)) flush();
    g_out[g_outn++] = c;
}

static void rawstr(const char* s) { while (*s) raw(*s++); }

// Blocks in the terminal server until a key arrives (no polling).
static int getkey(void) {
    for (;;) {
        flush();
        gonj_msg m = { .label = TERM_READKEY, .handle = HANDLE_NONE };
        int64_t r = gonj_call(H_TERM, &m);
        if (r < 0) { gonj_sleep(100); continue; }                      // terminal is gone
        if (m.data[0] != TERM_OK || !(m.data[1] & KEY_VALID)) continue;
        uint64_t k = m.data[1];
        if ((k & KEYMOD_CTRL) && (((k >> 8) & 0xFF) == 'c')) return 3;
        if (k & (KEYMOD_CTRL | KEYMOD_ALT | KEYMOD_GUI)) continue;
        return (int)((k >> 8) & 0xFF);
    }
}

// Pages long output: after a screenful, wait for a key. q stops the command.
static void more(void) {
    static const char msg[] = "-- more (q quits) --";
    rawstr(msg);
    flush();
    int k = getkey();
    for (size_t i = 0; i < sizeof(msg) - 1; i++) raw('\b');
    flush();
    if (k == 'q' || k == 'Q') g_quit = 1;
    if (k == 'q' || k == 'Q' || k == 3) g_quit = 1;
    g_row = 0;
}

static int emit(char c) {
    if (g_quit) return 0;
    raw(c);
    if (c == '\n') { g_col = 0; g_row++; }
    else if (++g_col >= g_cols) { g_col = 0; g_row++; }
    if (g_row >= g_rows) more();
    return !g_quit;
}

static int emits(const char* s) {
    while (*s) if (!emit(*s++)) return 0;
    return 1;
}

static int emitf(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static int emitf(const char* fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    return emits(buf);
}

static int emit_byte(uint8_t b) {
    if (b == '\n') return emit('\n');
    if (b == '\r') return 1;
    if (b == '\t') return emits("    ");
    if (b >= 0x20 && b < 0x7F) return emit((char) b);
    return emit('.');
}

static void command_start(void) { g_row = 0; g_col = 0; g_quit = 0; }

// ---------------------------------------------------------------- file system server
// Puts arg in the mailbox, calls the server, returns its status. The answer is in g_shared.
static int64_t fs(uint64_t op, uint64_t a, uint64_t b, const char* arg) {
    if (arg) {
        size_t n = strlen(arg);
        if (n > 4000) n = 4000;
        memcpy(g_shared, arg, n);
        g_shared[n] = 0;
    } else {
        g_shared[0] = 0;
    }
    gonj_msg m = { .label = op, .data = { a, b }, .handle = HANDLE_NONE };
    int64_t r = gonj_call(H_FS, &m);
    if (r < 0) {
        g_len = 0;
        emitf("file system server unavailable (%lld)\n", (long long) r);
        return r;
    }
    g_len = m.data[1];
    return (int64_t) m.data[0];
}

// For commands whose answer is text.
static void fs_text(uint64_t op, const char* arg) {
    fs(op, 0, 0, arg);
    if (g_len) emits(g_shared);
}

static int parse_num(const char* s, uint64_t* out) {
    uint64_t v = 0;
    uint32_t base = 10;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { base = 16; s += 2; }
    if (!*s) return 0;
    for (; *s; s++) {
        uint32_t d;
        if (*s >= '0' && *s <= '9') d = (uint32_t)(*s - '0');
        else if (base == 16 && *s >= 'a' && *s <= 'f') d = (uint32_t)(*s - 'a' + 10);
        else if (base == 16 && *s >= 'A' && *s <= 'F') d = (uint32_t)(*s - 'A' + 10);
        else return 0;
        v = v * base + d;
    }
    *out = v;
    return 1;
}

// ---------------------------------------------------------------- commands
static void cmd_help(int argc, char** argv);

static void cmd_clear(int argc, char** argv) { (void) argc; (void) argv; raw('\f'); flush(); }
static void cmd_lsblk(int argc, char** argv) { (void) argc; (void) argv; fs_text(FS_LSBLK, NULL); }
static void cmd_pwd(int argc, char** argv)   { (void) argc; (void) argv; fs(FS_PWD, 0, 0, NULL); emitf("%s\n", g_len ? g_shared : "(nothing mounted)"); }
static void cmd_cd(int argc, char** argv)    { if (fs(FS_CD, 0, 0, argc > 1 ? argv[1] : "/") != FS_OK && g_len) emits(g_shared); }
static void cmd_ls(int argc, char** argv)    { fs_text(FS_LS, argc > 1 ? argv[1] : ""); }

static void cmd_mount(int argc, char** argv) {
    if (argc == 1) { fs_text(FS_MOUNTS, NULL); return; }
    char line[LINE_MAX];
    snprintf(line, sizeof(line), "%s %s", argv[1], argc > 2 ? argv[2] : "");
    fs_text(FS_MOUNT, line);
}

static void cmd_umount(int argc, char** argv) {
    if (argc < 2) { emits("usage: umount <name>\n"); return; }
    fs_text(FS_UMOUNT, argv[1]);
}

static void cmd_cat(int argc, char** argv) {
    if (argc < 2) { emits("usage: cat <file>\n"); return; }
    uint64_t off = 0;
    for (;;) {
        int64_t st = fs(FS_READ, off, 4096, argv[1]);
        if (st != FS_OK) { if (g_len) emits(g_shared); return; }
        if (g_len == 0) break;
        for (uint64_t i = 0; i < g_len; i++)
            if (!emit_byte((uint8_t) g_shared[i])) return;
        off += g_len;
    }
    if (g_col != 0) emit('\n');
}

static void cmd_hexdump(int argc, char** argv) {
    if (argc < 2) { emits("usage: hexdump <file> [offset]\n"); return; }
    uint64_t off = 0;
    if (argc > 2 && !parse_num(argv[2], &off)) { emitf("hexdump: bad offset '%s'\n", argv[2]); return; }

    int64_t st = fs(FS_READ, off, 256, argv[1]);
    if (st != FS_OK) { if (g_len) emits(g_shared); return; }
    uint64_t n = g_len;
    uint8_t buf[256];
    memcpy(buf, g_shared, n);

    for (uint64_t i = 0; i < n; i += 16) {
        char line[96];
        int p = snprintf(line, sizeof(line), "%08llX  ", (unsigned long long)(off + i));
        for (uint64_t j = 0; j < 16; j++) {
            if (i + j < n) p += snprintf(line + p, sizeof(line) - (size_t) p, "%02X ", buf[i + j]);
            else           p += snprintf(line + p, sizeof(line) - (size_t) p, "   ");
        }
        line[p++] = '|';
        for (uint64_t j = 0; j < 16 && i + j < n; j++) {
            uint8_t c = buf[i + j];
            line[p++] = (c >= 0x20 && c < 0x7F) ? (char) c : '.';
        }
        line[p++] = '|';
        line[p++] = '\n';
        line[p] = 0;
        if (!emits(line)) return;
    }
    if (n == 0) emits("(end of file)\n");
}

static void cmd_echo(int argc, char** argv) {
    for (int i = 1; i < argc; i++) { if (i > 1) emit(' '); emits(argv[i]); }
    emit('\n');
}

static void cmd_uptime(int argc, char** argv) {
    (void) argc; (void) argv;
    uint64_t ms = gonj_uptime();
    emitf("up %llu.%03llu s\n", (unsigned long long)(ms / 1000), (unsigned long long)(ms % 1000));
}

typedef struct {
    const char* name;
    void (*fn)(int argc, char** argv);
    const char* help;
} Command;

static const Command g_commands[] = {
    {"help",    cmd_help,    "list commands"},
    {"clear",   cmd_clear,   "clear the screen"},
    {"lsblk",   cmd_lsblk,   "list disks and partitions"},
    {"mount",   cmd_mount,   "mount <device> [name]   (no args: list mounts)"},
    {"umount",  cmd_umount,  "umount <name>"},
    {"pwd",     cmd_pwd,     "print the working directory"},
    {"cd",      cmd_cd,      "cd [path]   (name:/dir also switches mounts)"},
    {"ls",      cmd_ls,      "ls [path]"},
    {"cat",     cmd_cat,     "cat <file>"},
    {"hexdump", cmd_hexdump, "hexdump <file> [offset]   (256 bytes)"},
    {"echo",    cmd_echo,    "echo [text]"},
    {"uptime",  cmd_uptime,  "time since the scheduler started"},
};
#define COMMAND_COUNT (sizeof(g_commands) / sizeof(g_commands[0]))

static void cmd_help(int argc, char** argv) {
    (void) argc; (void) argv;
    for (size_t i = 0; i < COMMAND_COUNT; i++)
        if (!emitf("  %-8s %s\n", g_commands[i].name, g_commands[i].help)) return;
}

// ---------------------------------------------------------------- input
static int tokenize(char* line, char** argv, int max) {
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

static void prompt(void) {
    fs(FS_PWD, 0, 0, NULL);
    if (g_len) { rawstr(g_shared); rawstr("> "); }
    else       rawstr("$> ");
    flush();
}

static void read_line(char* line) {
    size_t n = 0;
    for (;;) {
        int c = getkey();
        if (c == 3) { rawstr("^C\n"); flush(); line[0] = 0; return; }
        if (c == '\n') { raw('\n'); flush(); line[n] = 0; return; }
        if (c == '\b') { if (n) { n--; raw('\b'); flush(); } continue; }
        if (c == '\t') c = ' ';
        if (c < 0x20 || c >= 0x7F || n + 1 >= LINE_MAX) continue;
        line[n++] = (char) c;
        raw((char) c);
        flush();
    }
}

static void wait_program(int proc) {
    // a fresh endpoint each time, so a late Ctrl+C can't kill the next program
    int ev = (int) gonj_ep_create();
    if (ev < 0) return;
    gonj_msg m = { .label = TERM_SETINTR, .data = { EV_BREAK },
                   .handle = (uint32_t) gonj_dup(ev, R_SEND | R_DUP) };
    uint32_t sent = m.handle;
    gonj_call(H_TERM, &m);
    gonj_close((int) sent);

    if (gonj_watch(proc, ev, EV_EXIT) == 0) {
        gonj_msg n;
        while (gonj_recv(ev, &n) >= 0) {
            if (n.data[0] & EV_BREAK) gonj_kill(proc);
            if (n.data[0] & EV_EXIT) break;
        }
    }
    m = (gonj_msg){ .label = TERM_SETINTR, .handle = HANDLE_NONE };
    gonj_call(H_TERM, &m);
    gonj_close(ev);
}

static int run_program(int argc, char** argv) {
    static ProcessParams pp;
    memset(&pp, 0, sizeof(pp));
    pp.stdIn = 0; pp.stdOut = 1; pp.stdErr = 2; pp.fs = HANDLE_NONE;
    pp.net = 3;

    size_t n = 0;
    for (int i = 0; i < argc && n < sizeof(pp.cmdline) - 1; i++) {
        int q = argv[i][0] == 0;
        for (const char* s = argv[i]; *s; s++) if (*s == ' ' || *s == '\t') q = 1;
        n += (size_t) snprintf(pp.cmdline + n, sizeof(pp.cmdline) - n,
                               q ? "%s\"%s\"" : "%s%s", i ? " " : "", argv[i]);
    }
    fs(FS_PWD, 0, 0, NULL);
    if (g_len) str_copy(pp.cwd, g_shared, sizeof(pp.cwd));

    const char* cmd = argv[0];
    int hasPath = 0, hasExt = 0;
    for (const char* s = cmd; *s; s++) {
        if (*s == '/' || *s == ':') { hasPath = 1; hasExt = 0; }
        if (*s == '.') hasExt = 1;
    }
    char path[300];
    snprintf(path, sizeof(path), "%s%s%s", hasPath ? "" : "sata0:/bin/", cmd, hasExt ? "" : ".elf");

    uint64_t size;
    uint8_t* image = fs_load(H_FS, g_shared, path, &size);
    if (!image) return 0;

    flush();
    uint32_t caps[4] = { H_TERM, H_TERM, H_TERM, H_NET };
    const char* why = NULL;
    int64_t proc = elf_spawn_block(H_SPAWNER, "app", image, size, &pp, sizeof(pp), PARAMS_VA,
                                   0, caps, 4, &why);
    free(image);
    if (proc < 0) { emitf("%s: %s\n", cmd, why); return 1; }

    wait_program((int) proc);
    gonj_close((int) proc);
    return 1;
}

int main(void) {
    g_tshm = (int) gonj_shm_create(4096);
    g_tbuf = gonj_shm_map(g_tshm);
    g_events = (int) gonj_ep_create();
    if (g_tshm < 0 || !g_tbuf) { gonj_log("shell: no shared memory"); return 1; }
    gonj_msg tm = { .label = TERM_SETBUF, .data = { 4096 }, .handle = (uint32_t) g_tshm };
    if (gonj_call(H_TERM, &tm) < 0 || tm.data[0] != TERM_OK) { gonj_log("shell: terminal unavailable"); return 1; }
    gonj_msg im = { .label = TERM_INFO, .handle = HANDLE_NONE };
    if (gonj_call(H_TERM, &im) >= 0 && im.data[0] == TERM_OK && im.data[1]) {
        g_cols = (uint32_t)(im.data[1] >> 16);
        g_rows = (uint32_t)(im.data[1] & 0xFFFF);
    }

    int shm = (int) gonj_shm_create(BUF_BYTES);
    g_shared = gonj_shm_map(shm);
    if (shm < 0 || !g_shared) { gonj_log("shell: no shared memory"); return 1; }
    gonj_msg m = { .label = FS_SETBUF, .data = { BUF_BYTES }, .handle = (uint32_t) shm };
    int64_t r = gonj_call(H_FS, &m);
    int linked = r >= 0 && m.data[0] == FS_OK;

    rawstr("gonj shell. type 'help'\n");
    if (!linked) rawstr("(file system server unavailable: only echo, uptime, help and clear work)\n");
    flush();

    for (;;) {
        char line[LINE_MAX];
        char* argv[ARGS_MAX];
        if (linked) prompt(); else { rawstr("$> "); flush(); }
        read_line(line);
        int argc = tokenize(line, argv, ARGS_MAX);
        if (argc == 0) continue;

        command_start();
        int found = 0;
        for (size_t i = 0; i < COMMAND_COUNT; i++) {
            if (strcmp(argv[0], g_commands[i].name) == 0) { g_commands[i].fn(argc, argv); found = 1; break; }
        }
        if (!found && !run_program(argc, argv)) emitf("%s: command not found (try help)\n", argv[0]);
        flush();
    }
}

