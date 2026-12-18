#include "gonj_ipc.h"

static int64_t sys3(uint64_t n, uint64_t a, uint64_t b, uint64_t c) {
    return (int64_t) gonj_syscall3(n, a, b, c);
}

int64_t gonj_spawn_caps(int spawner, const char* name, uint64_t arg, const uint32_t* caps, uint64_t n) {
    uint64_t ret;
    register uint64_t r10 asm("r10") = arg;
    register uint64_t r8  asm("r8")  = (uint64_t) caps;
    register uint64_t r9  asm("r9")  = n;
    asm volatile("syscall" : "=a"(ret)
                 : "a"((uint64_t) 8), "D"((uint64_t) spawner), "S"(name), "d"(strlen(name)),
                   "r"(r10), "r"(r8), "r"(r9)
                 : "rcx", "r11", "memory");
    return (int64_t) ret;
}

int64_t gonj_ep_create(void)                  { return sys3(9, 0, 0, 0); }
int64_t gonj_send(int ep, gonj_msg* m)        { return sys3(10, ep, (uint64_t) m, 0); }
int64_t gonj_call(int ep, gonj_msg* m)        { return sys3(11, ep, (uint64_t) m, 0); }
int64_t gonj_recv(int ep, gonj_msg* m)        { return sys3(12, ep, (uint64_t) m, 0); }
int64_t gonj_reply(int r, gonj_msg* m)        { return sys3(13, r, (uint64_t) m, 0); }
int64_t gonj_notify(int ep, uint64_t bits)    { return sys3(14, ep, bits, 0); }
int64_t gonj_close(int h)                     { return sys3(15, h, 0, 0); }
int64_t gonj_dup(int h, uint32_t rights)      { return sys3(16, h, rights, 0); }
int64_t gonj_kill(int proc)                   { return sys3(17, proc, 0, 0); }
int64_t gonj_watch(int p, int ep, uint64_t b) { return sys3(18, p, ep, b); }
