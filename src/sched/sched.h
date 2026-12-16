#ifndef SCHED_HEADER
#define SCHED_HEADER

#include <stdbool.h>
#include <stdint.h>
#include "../interrupts/trapframe.h"
#include "../paging/address_space.h"

typedef enum { T_READY, T_RUNNING, T_SLEEPING, T_DEAD } ThreadState;

typedef struct Process {
    uint32_t      pid;
    char          name[16];
    AddressSpace* as;
    // threads that still own a kernel stack
    uint32_t      threads;
    // next free address for SYS_MAP
    uint64_t      mmapNext;
    // pages handed out by SYS_MAP so far
    uint64_t      mappedPages;
} Process;

typedef struct Thread {
    // saved kernel RSP while not running
    uint64_t    ksp;
    uint64_t    kstackBase, kstackTop;
    // NULL for kernel threads
    Process*    proc;
    ThreadState state;
    uint32_t    id, slot;
    // scheduler ticks (ms)
    uint64_t    wakeAt;
    uint32_t    timeslice;
    char        name[16];
} Thread;

// Call after CPU_InitBSP(). The boot context becomes thread 0.
void Sched_Init(void);

// Timer interrupt hook (called from IsrDispatch after the EOI, interrupts off).
void Sched_Tick(TrapFrame* tf);

// Milliseconds since Sched_Init (counts APIC timer ticks).
uint64_t Sched_Uptime(void);

void Sched_Yield(void);
void Sched_Sleep(uint64_t ms);
// Frees dead threads (kernel stacks) and processes without threads. Call from the boot thread.
void Sched_Reap(void);

void     Thread_Exit(void) __attribute__((noreturn));
Thread*  Thread_Current(void);
Process* Proc_Current(void);

Thread*  Thread_CreateKernel(const char* name, void (*fn)(void*), void* arg);
// Maps `image` at AS_USER_BASE (read+execute), gives it a stack and starts one thread there.
Process* Proc_SpawnFlat(const char* name, const void* image, uint64_t len);
// Loads a static ELF into a new address space and starts one thread at its entry point.
// `arg` arrives in RDI. Returns NULL (and logs the reason) on failure.
Process* Proc_SpawnElf(const char* name, const void* image, uint64_t size, uint64_t arg);

#endif // !SCHED_HEADER
