#include "../gonj_console.h"

int64_t gonj_console_write(int con, const char* s, size_t len) {
    return (int64_t) gonj_syscall3(30, (uint64_t) con, (uint64_t) s, len);
}
int64_t gonj_console_read(int con) { return (int64_t) gonj_syscall3(31, (uint64_t) con, 0, 0); }
int64_t gonj_console_info(int con) { return (int64_t) gonj_syscall3(32, (uint64_t) con, 0, 0); }
