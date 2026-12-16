#ifndef SCHED_SYSCALL_HEADER
#define SCHED_SYSCALL_HEADER

#include "../interrupts/trapframe.h"

// ABI: RAX = number, args in RDI RSI RDX R10 R8 R9, result in RAX. RCX and R11 are clobbered
// by SYSCALL itself; everything else is preserved (including SSE state).
#define SYS_LOG    1   // (const char* msg, uint64_t len)  -> 0 / -1
#define SYS_YIELD  2   // ()
#define SYS_SLEEP  3   // (uint64_t ms)
#define SYS_EXIT   4   // (uint64_t code)       -> !
#define SYS_GETPID 5   // ()                    -> pid
#define SYS_MAP    7   // (uint64_t size)       -> address of fresh zeroed RW pages / -1
#define SYS_SPAWN  8   // (name, nameLen, arg)  -> pid of the new process / -1
#define SYS_UPTIME 6   // ()                    -> milliseconds since boot of the scheduler

// Enables SYSCALL/SYSRET (EFER.SCE, STAR, LSTAR, SFMASK). Call after CPU_InitBSP().
void Syscall_Init(void);

// Called by SyscallEntry with the saved frame.
void SyscallDispatch(TrapFrame* tf);

#endif // !SCHED_SYSCALL_HEADER
