#include "../../include/stdio.h"
#include "../../gonj_ipc.h"
#include "../proto/io.h"
#include "../proto/process.h"
#include "stdlib.h"

extern const ProcessParams* __params;
FILE __std[3] = { {0}, {1}, {2} };

static int handle_of(const FILE* f) {
    uint32_t h = f->std == 0 ? __params->stdIn : f->std == 1 ? __params->stdOut : __params->stdErr;
    return h == HANDLE_NONE ? -1 : (int) h;
}

// Our WriteFile.
static int write_all(FILE* f, const char* s, size_t n) {
    int h = handle_of(f);
    if (h < 0) return EOF;
    while (n) {
        size_t k = n < IO_CHUNK ? n : IO_CHUNK;
        gonj_msg m = { .label = IO_WRITE, .data = { k }, .handle = HANDLE_NONE };
        memcpy(&m.data[1], s, k);
        if (gonj_call(h, &m) < 0 || (int64_t) m.data[0] < 0) return EOF;
        s += k;
        n -= k;
    }
    return 0;
}

int vfprintf(FILE* f, const char* fmt, va_list ap) {
    char small[256];
    va_list again;
    va_copy(again, ap);
    int n = vsnprintf(small, sizeof(small), fmt, ap);
    char* out = small;
    if (n >= (int) sizeof(small)) {
        out = malloc((size_t) n + 1);
        if (out) vsnprintf(out, (size_t) n + 1, fmt, again);
    }
    va_end(again);
    if (!out) return EOF;
    int r = write_all(f, out, (size_t) n);
    if (out != small) free(out);
    return r ? r : n;
}

int fprintf(FILE* f, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vfprintf(f, fmt, ap);
    va_end(ap);
    return n;
}

int printf(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vfprintf(stdout, fmt, ap);
    va_end(ap);
    return n;
}

int fputs(const char* s, FILE* f) { return write_all(f, s, strlen(s)); }
int puts(const char* s)           { return fputs(s, stdout) || write_all(stdout, "\n", 1) ? EOF : 0; }
int putchar(int c)                { char b = (char) c; return write_all(stdout, &b, 1) ? EOF : (unsigned char) b; }

static int read_char(void) {
    static char buf[IO_CHUNK];
    static size_t len, pos;
    if (pos == len) {
        int h = handle_of(stdin);
        if (h < 0) return EOF;
        gonj_msg m = { .label = IO_READ, .data = { IO_CHUNK }, .handle = HANDLE_NONE };
        if (gonj_call(h, &m) < 0) return EOF;
        int64_t n = (int64_t) m.data[0];
        if (n == IO_INTERRUPTED) exit(130);
        if (n <= 0 || n > IO_CHUNK) return EOF;
        memcpy(buf, &m.data[1], (size_t) n);
        len = (size_t) n;
        pos = 0;
    }
    return (unsigned char) buf[pos++];
}

int getchar(void) { return read_char(); }

char* fgets(char* s, int n, FILE* f) {
    if (f != stdin || n <= 0) return NULL;
    int i = 0;
    while (i + 1 < n) {
        int c = read_char();
        if (c == EOF) break;
        s[i++] = (char) c;
        if (c == '\n') break;
    }
    s[i] = 0;
    return i ? s : NULL;
}
