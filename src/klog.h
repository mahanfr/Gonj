#ifndef KLOG_HEADER
#define KLOG_HEADER

#include <stdint.h>

// Kernel log: printf-style, one line per call (no trailing newline needed). Goes to the serial
// port and into a ring buffer of the last 128 lines (shell command `dmesg`). It never touches
// the framebuffer, so it can't scramble the shell.
void        Klog(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
uint32_t    Klog_Count(void);                 // lines currently stored
const char* Klog_Get(uint32_t index);         // 0 = oldest

#endif // !KLOG_HEADER
