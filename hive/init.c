#include "gonj.h"

// First process. Starts the other bundle programs and reports what happened.
int gonj_main(uint64_t arg) {
    gonj_logf("init: started, pid %llu, arg %llu", (unsigned long long) gonj_pid(), (unsigned long long) arg);

    int64_t hello = gonj_spawn("hello", 7);
    int64_t mem   = gonj_spawn("memtest", 0);
    int64_t crash = gonj_spawn("crash", 0);
    int64_t none  = gonj_spawn("no-such-program", 0);
    gonj_logf("init: spawned hello=%lld memtest=%lld crash=%lld", (long long) hello, (long long) mem, (long long) crash);
    gonj_logf("init: spawn(no-such-program) = %lld", (long long) none);

    gonj_sleep(1500);
    gonj_log("init: done");
    return 0;
}
