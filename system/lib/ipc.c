#include "../gonj_ipc.h"
#include <stdint.h>

static int64_t sys3(uint64_t n, uint64_t a, uint64_t b, uint64_t c) {
    return (int64_t) gonj_syscall3(n, a, b, c);
}

static int64_t sys6(uint64_t n, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    uint64_t ret;
    register uint64_t r10 asm("r10") = d;
    register uint64_t r8  asm("r8")  = e;
    register uint64_t r9  asm("r9")  = f;
    asm volatile("syscall" : "=a"(ret) : "a"(n), "D"(a), "S"(b), "d"(c), "r"(r10), "r"(r8), "r"(r9)
                 : "rcx", "r11", "memory");
    return (int64_t) ret;
}

static int64_t sys4(uint64_t n, uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
    uint64_t ret;
    register uint64_t r10 asm("r10") = d;
    asm volatile("syscall" : "=a"(ret) : "a"(n), "D"(a), "S"(b), "d"(c), "r"(r10) : "rcx", "r11", "memory");
    return (int64_t) ret;
}

int64_t gonj_spawn_caps(int spawner, const char* name, uint64_t arg, const uint32_t* caps, uint64_t n) {
    uint64_t len = strlen(name);
    uint64_t ret;
    register uint64_t r10 asm("r10") = arg;
    register uint64_t r8  asm("r8")  = (uint64_t) caps;
    register uint64_t r9  asm("r9")  = n;
    asm volatile("syscall" : "=a"(ret)
                 : "a"((uint64_t) 8), "D"((uint64_t) spawner), "S"(name), "d"(len),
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

int64_t gonj_derive(int cap, uint64_t a, uint64_t b, uint32_t rights) {
    return sys4(25, cap, a, b, rights);
}
void*   gonj_mmio_map(int mmio, uint64_t offset, uint64_t size) {
    int64_t r = sys3(19, mmio, offset, size);
    return r < 0 ? NULL : (void*) r;
}
void*   gonj_dma_alloc(int dma, uint64_t size, uint64_t* phys) {
    int64_t r = sys3(20, dma, size, (uint64_t) phys);
    return r < 0 ? NULL : (void*) r;
}
int64_t gonj_io_in(int io, uint16_t port, int width)                  { return sys3(21, io, port, width); }
int64_t gonj_io_out(int io, uint16_t port, int width, uint32_t value) { return sys4(22, io, port, width, value); }
int64_t gonj_irq_bind(int irq, int ep, uint64_t bits, uint32_t flags) { return sys4(23, irq, ep, bits, flags); }
int64_t gonj_irq_msi(int pool, int ep, uint64_t bits, gonj_msi* out)  { return sys4(26, pool, ep, bits, (uint64_t) out); }
int64_t gonj_irq_ack(int irq)                                         { return sys3(24, irq, 0, 0); }

int64_t gonj_shm_create(uint64_t size) { return sys3(27, size, 0, 0); }

void* gonj_shm_map(int shm) {
    int64_t r = sys3(28, shm, 0, 0);
    return r < 0 ? NULL : (void*) r;
}

int64_t gonj_shm_unmap(void* addr) { return sys3(29, (uint64_t) addr, 0, 0); }

int64_t gonj_proc_create(int spawner, const char* name) {
    return sys3(33, spawner, (uint64_t) name, strlen(name));
}
int64_t gonj_proc_load(int proc, uint64_t va, uint64_t memsz, const void* src, uint64_t filesz, uint32_t flags) {
    return sys6(34, proc, va, memsz, (uint64_t) src, filesz, flags);
}
int64_t gonj_proc_start(int proc, uint64_t entry, uint64_t arg, const uint32_t* caps, uint64_t n) {
    return sys6(35, proc, entry, arg, (uint64_t) caps, n, 0);
}
