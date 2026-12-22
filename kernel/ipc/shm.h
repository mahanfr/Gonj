#ifndef IPC_SHM_HEADER
#define IPC_SHM_HEADER

#include "../interrupts/trapframe.h"
#include "../sched/sched.h"

// Shared memory: a contiguous block of frames that can be mapped by every process
// holding a capability to it. The capability's rights decide: R_USE maps it
// (read-only), R_USE|R_WRITE maps it writable, R_DUP lets the holder pass it on.
// SYS_DUP with fewer rights makes a read-only handle.
#define SYS_SHM_CREATE 27   // (size)    -> handle with R_USE|R_WRITE|R_DUP
#define SYS_SHM_MAP    28   // (handle)  -> user address of the whole object
#define SYS_SHM_UNMAP  29   // (address)

struct ShmObj {
    uint32_t refs;
    uint64_t phys, pages;
};

int64_t Shm_Syscall(TrapFrame* tf);
void    Shm_Release(ShmObj* o);
void    Shm_ProcessCleanup(Process* p);

#endif
