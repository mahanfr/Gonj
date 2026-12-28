#include "../gonj.h"
#include <stdint.h>

void gonj_start(uint64_t arg);

void gonj_exit(int code) {
    gonj_syscall3(SYS_EXIT, (uint64_t)(int64_t) code, 0, 0);
    for (;;) asm volatile("ud2");
}

void gonj_start(uint64_t arg) { gonj_exit(gonj_main(arg)); }

uint64_t gonj_pid(void)    { return gonj_syscall3(SYS_GETPID, 0, 0, 0); }
uint64_t gonj_uptime(void) { return gonj_syscall3(SYS_UPTIME, 0, 0, 0); }
void     gonj_yield(void)  { gonj_syscall3(SYS_YIELD, 0, 0, 0); }
void     gonj_sleep(uint64_t ms) { gonj_syscall3(SYS_SLEEP, ms, 0, 0); }

void* gonj_map(uint64_t size) {
    uint64_t r = gonj_syscall3(SYS_MAP, size, 0, 0);
    return r == (uint64_t) -1 ? NULL : (void*) r;
}

void gonj_log(const char* s) { gonj_syscall3(SYS_LOG, (uint64_t) s, strlen(s), 0); }

void gonj_logf(const char* fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    gonj_log(buf);
}

// ---- string/memory primitives (the compiler also emits calls to these)
void* memcpy(void* dst, const void* src, size_t n) {
    void* r = dst;
    asm volatile("rep movsb" : "+D"(dst), "+S"(src), "+c"(n) : : "memory");
    return r;
}

void* memmove(void* dst, const void* src, size_t n) {
    uint8_t* d = dst;
    const uint8_t* s = src;
    if (d == s || n == 0) return dst;
    if (d < s || d >= s + n) return memcpy(dst, src, n);
    while (n--) d[n] = s[n];
    return dst;
}

void* memset(void* dst, int c, size_t n) {
    void* r = dst;
    asm volatile("rep stosb" : "+D"(dst), "+c"(n) : "a"(c) : "memory");
    return r;
}

int memcmp(const void* a, const void* b, size_t n) {
    const uint8_t *p = a, *q = b;
    for (size_t i = 0; i < n; i++)
        if (p[i] != q[i]) return (int) p[i] - (int) q[i];
    return 0;
}

size_t strlen(const char* s) {
    size_t n = 0;
    while (s[n]) n++;
    return n;
}

int strcmp(const char* a, const char* b) {
    while (*a && *a == *b) { a++; b++; }
    return (unsigned char) *a - (unsigned char) *b;
}

char strlower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

int strcasecmp(const char* a, const char* b) {
    while (*a && strlower(*a) == strlower(*b)) { a++; b++; }
    return (unsigned char) strlower(*a) - (unsigned char) strlower(*b);
}

void str_copy(char* dst, const char* src, size_t cap) {
    size_t i = 0;
    if (cap == 0) return;
    for (; i + 1 < cap && src[i]; i++) dst[i] = src[i];
    dst[i] = 0;
}

size_t gonj_utf1628(const uint16_t* src, size_t n, char* dst, size_t cap) {
    size_t o = 0;
    if (cap == 0) return 0;

    for (size_t i = 0; i < n; i++) {
        uint32_t c = src[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < n && src[i + 1] >= 0xDC00 && src[i + 1] < 0xE000) {
            c = 0x10000 + ((c - 0xD800) << 10) + (uint32_t)(src[i + 1] - 0xDC00);
            i++;
        }

        uint8_t t[4];
        size_t len;
        if (c < 0x80) {
            t[0] = (uint8_t) c;
            len = 1;
        } else if (c < 0x800) {
            t[0] = (uint8_t)(0xC0 | (c >> 6));
            t[1] = (uint8_t)(0x80 | (c & 0x3F));
            len = 2;
        } else if (c < 0x10000) {
            t[0] = (uint8_t)(0xE0 | (c >> 12));
            t[1] = (uint8_t)(0x80 | ((c >> 6) & 0x3F));
            t[2] = (uint8_t)(0x80 | (c & 0x3F));
            len = 3;
        } else {
            t[0] = (uint8_t)(0xF0 | (c >> 18));
            t[1] = (uint8_t)(0x80 | ((c >> 12) & 0x3F));
            t[2] = (uint8_t)(0x80 | ((c >> 6) & 0x3F));
            t[3] = (uint8_t)(0x80 | (c & 0x3F));
            len = 4;
        }

        if (o + len + 1 > cap) break;
        for (size_t j = 0; j < len; j++) dst[o++] = (char) t[j];
    }
    dst[o] = 0;
    return o;
}

uint16_t gonj_le16(const uint8_t* p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}

uint32_t gonj_le32(const uint8_t* p) {
    return (uint32_t) p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24);
}

uint64_t gonj_le64(const uint8_t* p) { return (uint64_t) gonj_le32(p) | ((uint64_t) gonj_le32(p + 4) << 32); }

uint16_t gonj_hton16(uint16_t val) {
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    return (uint16_t)((val << 8) | (val >> 8));
#else
    return val;
#endif
}

