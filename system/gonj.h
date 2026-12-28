#ifndef GONJ_H
#define GONJ_H

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#define SYS_LOG    1
#define SYS_YIELD  2
#define SYS_SLEEP  3
#define SYS_EXIT   4
#define SYS_GETPID 5
#define SYS_UPTIME 6
#define SYS_MAP    7

// ABI: number in RAX, args in RDI RSI RDX R10 R8 R9, result in RAX. SYSCALL clobbers RCX and R11.
static inline uint64_t gonj_syscall3(uint64_t n, uint64_t a, uint64_t b, uint64_t c) {
    uint64_t ret;
    asm volatile("syscall" : "=a"(ret) : "a"(n), "D"(a), "S"(b), "d"(c) : "rcx", "r11", "memory");
    return ret;
}

// ---- process
void     gonj_exit(int code) __attribute__((noreturn));
uint64_t gonj_pid(void);
// System uptime in ms
uint64_t gonj_uptime(void);
void     gonj_yield(void);
void     gonj_sleep(uint64_t ms);
// fresh zeroed read/write pages, NULL on failure
void*    gonj_map(uint64_t size);

// ---- logging (one line per call, goes to the kernel log / serial port)
void gonj_log(const char* s);
void gonj_logf(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

// ---- formatting: %s %c %d %i %u %x %X %p %% with flags - 0, width, .precision, * and l/ll/z
int vsnprintf(char* buf, size_t cap, const char* fmt, va_list ap);
int snprintf(char* buf, size_t cap, const char* fmt, ...) __attribute__((format(printf, 3, 4)));

// ---- libc subset
void*    malloc(size_t n);
void     free(void* p);
void*    calloc(size_t n, size_t size);
void*    realloc(void* p, size_t n);
void*    memcpy(void* dst, const void* src, size_t n);
void*    memmove(void* dst, const void* src, size_t n);
void*    memset(void* dst, int c, size_t n);
int      memcmp(const void* a, const void* b, size_t n);
size_t   strlen(const char* s);
int      strcmp(const char* a, const char* b);
char     strlower(char c);
int      strcasecmp(const char* a, const char* b);
void     str_copy(char* dst, const char* src, size_t cap);
size_t   gonj_utf1628(const uint16_t* src, size_t n, char* dst, size_t cap);
uint16_t gonj_le16(const uint8_t* p);
uint32_t gonj_le32(const uint8_t* p);
uint64_t gonj_le64(const uint8_t* p);
uint16_t gonj_hton16(uint16_t val);
#define  gonj_ntoh16(val) gonj_hton16(val)

// every program defines this; its return value is the exit code
int gonj_main(uint64_t arg);

#endif // !GONJ_H
