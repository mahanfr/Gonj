#ifndef GONJ_IPC_H
#define GONJ_IPC_H

#include "gonj.h"

#define HANDLE_NONE 0xFFFFFFFFu
#define MSG_NOTIFY  (~0ULL)

#define MAP_WRITE 1
#define MAP_EXEC  2

#define R_SEND  (1u << 0)
#define R_RECV  (1u << 1)
#define R_DUP   (1u << 2)
#define R_KILL  (1u << 3)
#define R_WATCH (1u << 4)
#define R_SPAWN (1u << 5)
#define R_USE   (1u << 6)
#define R_WRITE (1u << 7)

typedef struct {
    uint64_t label;
    uint64_t data[4];
    uint32_t handle;
    uint32_t reply;
} gonj_msg;

// All return >= 0 on success, negative on error.
int64_t gonj_spawn_caps(int spawner, const char* name, uint64_t arg, const uint32_t* caps, uint64_t n);
int64_t gonj_ep_create(void);
int64_t gonj_send(int ep, gonj_msg* m);
int64_t gonj_call(int ep, gonj_msg* m);
int64_t gonj_recv(int ep, gonj_msg* m);
int64_t gonj_reply(int reply, gonj_msg* m);
int64_t gonj_notify(int ep, uint64_t bits);
int64_t gonj_close(int h);
int64_t gonj_dup(int h, uint32_t rights);
int64_t gonj_kill(int proc);
int64_t gonj_watch(int proc, int ep, uint64_t bits);
int64_t gonj_proc_create(int spawner, const char* name);
int64_t gonj_proc_load(int proc, uint64_t va, uint64_t memsz, const void* src, uint64_t filesz, uint32_t flags);
int64_t gonj_proc_start(int proc, uint64_t entry, uint64_t arg, const uint32_t* caps, uint64_t n);

// (all return >= 0 on success, negative on error)
// Handles given to init by the kernel: 0 spawner, 1 MMIO, 2 I/O ports, 3 GSIs, 4 MSI pool, 5 DMA.
typedef struct {
    uint64_t addr;
    uint32_t data;
    uint32_t pad;
} gonj_msi;

// range caps: offset, size. DMA: max address, pages
int64_t gonj_derive(int cap, uint64_t a, uint64_t b, uint32_t rights);
// NULL on error
void*   gonj_mmio_map(int mmio, uint64_t offset, uint64_t size);
// NULL on error
void*   gonj_dma_alloc(int dma, uint64_t size, uint64_t* phys);
int64_t gonj_io_in(int io, uint16_t port, int width);
int64_t gonj_io_out(int io, uint16_t port, int width, uint32_t value);
// flags: 1 level, 2 active low
int64_t gonj_irq_bind(int irq, int ep, uint64_t bits, uint32_t flags);
int64_t gonj_irq_msi(int pool, int ep, uint64_t bits, gonj_msi* out);
int64_t gonj_irq_ack(int irq);

// Shared memory. create returns a handle (R_USE|R_WRITE|R_DUP). Make a read-only copy with
// gonj_dup(h, R_USE | R_DUP). Mapping covers the whole object; NULL on error.
int64_t gonj_shm_create(uint64_t size);
void*   gonj_shm_map(int shm);
int64_t gonj_shm_unmap(void* addr);

#endif
