#include "gonj.h"

int gonj_main(uint64_t arg) {
    gonj_logf("hello: %s %d %u %x %llu [%5d|%-5d|%05d] arg=%llu", "formats", -42, 42u, 0xBEEF,
              1ULL << 40, 7, 7, 7, (unsigned long long) arg);

    char* s = malloc(64);
    if (!s) { gonj_log("hello: malloc failed"); return 1; }
    gonj_snprintf(s, 64, "heap string from pid %llu", (unsigned long long) gonj_pid());
    gonj_logf("hello: %s", s);
    free(s);

    gonj_sleep(200);
    gonj_log("hello: bye");
    return 0;
}
