#include "gonj.h"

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

int64_t gonj_spawn(const char* name, uint64_t arg) {
    return (int64_t) gonj_syscall3(SYS_SPAWN, (uint64_t) name, strlen(name), arg);
}

void gonj_log(const char* s) { gonj_syscall3(SYS_LOG, (uint64_t) s, strlen(s), 0); }

void gonj_logf(const char* fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    gonj_vsnprintf(buf, sizeof(buf), fmt, ap);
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
