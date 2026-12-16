#include "gonj.h"

// Dereferences a kernel address: the kernel must kill this process and carry on.
int gonj_main(uint64_t arg) {
    (void) arg;
    gonj_log("crash: about to touch kernel memory");
    *(volatile int*) 0x200000 = 1;
    gonj_log("crash: SURVIVED (this must never print)");
    return 0;
}
