#ifndef IPC_HEADER
#define IPC_HEADER

#include "../sched/sched.h"
#include "../interrupts/trapframe.h"

// (spawner, name, nameLen, arg, handles*, count) -> process handle
#define SYS_SPAWN      8
// () -> handle
#define SYS_EP_CREATE  9
// (ep, msg*) [blocks until received]
#define SYS_SEND       10
// (ep, msg*) send, wait for the reply into msg
#define SYS_CALL       11
// (ep, msg*) [blocks]
#define SYS_RECV       12
// (reply, msg*) never blocks, consumes the handle
#define SYS_REPLY      13
// (ep, bits) [never blocks]
#define SYS_NOTIFY     14
// (handle)
#define SYS_CLOSE      15
// (handle, rights) -> handle with a subset of the rights
#define SYS_DUP        16
// (proc)
#define SYS_KILL       17
// (proc, ep, bits) [notify ep when proc dies]
#define SYS_WATCH      18
// (spawner, name, nameLen) -> process handle, not running yet
#define SYS_PROC_CREATE 33
// (proc, vaddr, memsz, src, filesz, flags: 1 write, 2 exec)
#define SYS_PROC_LOAD   34
// (proc, entry, arg, handles*, count)
#define SYS_PROC_START  35


#define E_BADH    (-1)
#define E_RIGHTS  (-2)
#define E_DEAD    (-3)
#define E_INVAL   (-4)
#define E_NOMEM   (-5)

Cap*     Ipc_CapGet(Process* p, uint64_t h, CapType t, uint8_t rights, int64_t* err);
void     Ipc_CapRef(const Cap* c);
void     Ipc_CapDrop(Cap* c);
uint32_t Ipc_CapInstall(Process* p, Cap c);
bool     Ipc_HasFreeSlot(const Process* p);
void     Ipc_Signal(Endpoint* ep, uint64_t bits);

int64_t Ipc_Syscall(TrapFrame* tf);
// init Spawners
void    Ipc_GrantSpawner(Process* p);
// unlink a thread that is killed
void    Ipc_ThreadAbort(Thread* t);
// drop all handles, notify the watcher
void    Ipc_ProcessCleanup(Process* p);

#endif
