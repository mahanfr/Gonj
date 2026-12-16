#include "klog.h"
#include <stdarg.h>
#include "apic/apic.h"
#include "io/serial.h"
#include "stb_sprintf.h"

#define KLOG_LINES    128
#define KLOG_LINE_MAX 160

static char     g_lines[KLOG_LINES][KLOG_LINE_MAX];
static uint32_t g_total;

void Klog(const char* fmt, ...) {
    char msg[KLOG_LINE_MAX - 16];
    va_list va;
    va_start(va, fmt);
    stbsp_vsnprintf(msg, (int) sizeof(msg), fmt, va);
    va_end(va);

    char* slot = g_lines[g_total % KLOG_LINES];
    stbsp_snprintf(slot, KLOG_LINE_MAX, "[%6llu] %s", (unsigned long long) APIC_GetUptimeMs(), msg);
    g_total++;
    Serial_WriteLine(slot);
}

uint32_t Klog_Count(void) { return g_total < KLOG_LINES ? g_total : KLOG_LINES; }

const char* Klog_Get(uint32_t index) {
    uint32_t start = g_total > KLOG_LINES ? g_total - KLOG_LINES : 0;
    return g_lines[(start + index) % KLOG_LINES];
}
