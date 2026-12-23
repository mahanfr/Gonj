#include "sched.h"
#include <stddef.h>
#include "../cpu/percpu.h"
#include "../gdt/gdt.h"
#include "../interrupts/isr.h"
#include "../klog.h"
#include "../panic.h"
#include "../memory.h"
#include "../memory/heap.h"
#include "../paging/address_space.h"
#include "../paging/page_frame_allocator.h"
#include "../paging/page_table_manager.h"
#include "../proc/elf.h"
#include "../proc/uservm.h"
#include "../utils/str.h"
#include "../ipc/ipc.h"

// Non-preemptible kernel: threads switch only (a) from the timer interrupt when it hit user
// mode, or (b) at explicit Sched_Yield/Sleep/Exit points. All scheduler state is touched
// with interrupts off, so the timer handler and kernel code never race.

#define MAX_THREADS      64
#define KSTACK_PAGES     4
#define QUANTUM_TICKS    10
#define USER_STACK_BASE  (AS_USER_BASE + 0x1000000ULL)
#define USER_STACK_PAGES 8
#define RFLAGS_IF        (1ULL << 9)

extern void Context_Switch(uint64_t* prevKsp, uint64_t nextKsp);
extern void KernelThreadStart(void);
extern void IntExit(void);

static Thread*  g_threads[MAX_THREADS];
static Thread*  g_current;
static bool     g_ready;
static uint64_t g_ms;
static uint32_t g_nextPid = 1;
static uint32_t g_nextTid = 1;

static uint64_t SaveFlagsAndCli(void) {
    uint64_t flags;
    asm volatile("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    return flags;
}

static void RestoreFlags(uint64_t flags) {
    if (flags & RFLAGS_IF) asm volatile("sti" : : : "memory");
}

Thread*  Thread_Current(void) { return g_current; }
uint64_t Sched_Uptime(void)   { return g_ms; }
Process* Proc_Current(void)   { return g_current ? g_current->proc : NULL; }

void Sched_Init(void) {
    if (!ISR_IsInstalled())
        Panic("Sched_Init: IDT still routes the timer/exceptions to the old handlers - call ISR_Install() AFTER every INTH_SetInterruptHandler call");
    Thread* boot = MEM_Malloc(sizeof(Thread));
    if (!boot) return;
    MEM_Set(boot, 0, sizeof(Thread));
    Str_Copy(boot->name, "boot", sizeof(boot->name));
    boot->state = T_RUNNING;
    g_threads[0] = boot;
    g_current = boot;
    CPU_Current()->currentThread = boot;
    g_ready = true;
}

static Thread* PickNext(void) {
    uint32_t cur = g_current->slot;
    for (uint32_t k = 1; k <= MAX_THREADS; k++) {
        Thread* t = g_threads[(cur + k) % MAX_THREADS];
        if (t && t->state == T_READY) return t;
    }
    return g_current->state == T_RUNNING ? g_current : NULL;
}

// Interrupts must be off.
static void SwitchTo(Thread* next) {
    Thread* prev = g_current;
    if (prev->state == T_RUNNING) prev->state = T_READY;
    next->state = T_RUNNING;
    g_current = next;

    AddressSpace* as = next->proc ? next->proc->as : AS_Kernel();
    if (AS_Current() != as) AS_Switch(as);

    PerCpu* cpu = CPU_Current();
    cpu->kernelStack   = next->kstackTop;
    cpu->currentThread = next;
    if (next->kstackTop) GDT_SetKernelStack(next->kstackTop);

    Context_Switch(&prev->ksp, next->ksp);
}

// Interrupts must be off. Returns when the calling thread runs again.
static void Schedule(void) {
    Thread* next;
    while ((next = PickNext()) == NULL) {
        asm volatile("sti; hlt; cli" : : : "memory");
    }
    if (next == g_current) { next->state = T_RUNNING; return; }
    SwitchTo(next);
}

void Sched_Tick(TrapFrame* tf) {
    if (!g_ready) return;
    g_ms++;
    for (uint32_t i = 0; i < MAX_THREADS; i++) {
        Thread* t = g_threads[i];
        if (t && t->state == T_SLEEPING && t->wakeAt <= g_ms) t->state = T_READY;
    }

    if (!(tf->cs & 3)) return;
    if (g_current->timeslice > 1) { g_current->timeslice--; return; }
    g_current->timeslice = QUANTUM_TICKS;
    Schedule();
}

void Sched_Yield(void) {
    if (!g_ready) return;
    uint64_t f = SaveFlagsAndCli();
    Schedule();
    RestoreFlags(f);
}

void Sched_Sleep(uint64_t ms) {
    if (!g_ready) return;
    uint64_t f = SaveFlagsAndCli();
    g_current->wakeAt = g_ms + ms;
    g_current->state = T_SLEEPING;
    Schedule();
    RestoreFlags(f);
}

void Sched_Block(void) {
    g_current->state = T_BLOCKED;
    Schedule();
}

void Sched_Wake(Thread* t) {
    if (t->state == T_BLOCKED) t->state = T_READY;
}

Thread* Sched_FindThread(uint32_t tid) {
    for (uint32_t i = 0; i < MAX_THREADS; i++)
        if (g_threads[i] && g_threads[i]->id == tid && g_threads[i]->state != T_DEAD) return g_threads[i];
    return NULL;
}

Process* Sched_FindProcess(uint32_t pid) {
    for (uint32_t i = 0; i < MAX_THREADS; i++) {
        Thread* t = g_threads[i];
        if (t && t->proc && t->proc->pid == pid && t->state != T_DEAD) return t->proc;
    }
    return NULL;
}

// Safe because a thread that isn't running holds no kernel resources except what
// Ipc_ThreadAbort releases. Keep that true when you add new blocking syscalls.
bool Sched_KillProcess(uint32_t pid) {
    bool found = false;
    for (uint32_t i = 0; i < MAX_THREADS; i++) {
        Thread* t = g_threads[i];
        if (!t || !t->proc || t->proc->pid != pid || t->state == T_DEAD) continue;
        Ipc_ThreadAbort(t);
        t->state = T_DEAD;
        found = true;
    }
    return found;
}

void Thread_Exit(void) {
    SaveFlagsAndCli();
    g_current->state = T_DEAD;
    Schedule();
    for (;;) asm volatile("hlt");
}

static Thread* NewThread(const char* name, Process* proc) {
    Thread* t = MEM_Malloc(sizeof(Thread));
    if (!t) return NULL;
    MEM_Set(t, 0, sizeof(Thread));
    void* stack = PFA_RequestContiguous(KSTACK_PAGES, 0);
    if (!stack) { MEM_Free(t); return NULL; }

    t->kstackBase = (uint64_t) stack;
    t->kstackTop  = t->kstackBase + KSTACK_PAGES * MEM_FRAME_SIZE;
    t->proc       = proc;
    t->id         = g_nextTid++;
    t->timeslice  = QUANTUM_TICKS;
    Str_Copy(t->name, name, sizeof(t->name));
    return t;
}

static void FreeThread(Thread* t) {
    PFA_FreePages((void*) t->kstackBase, KSTACK_PAGES);
    MEM_Free(t);
}

static bool Publish(Thread* t) {
    uint64_t f = SaveFlagsAndCli();
    for (uint32_t slot = 1; slot < MAX_THREADS; slot++) {
        if (g_threads[slot]) continue;
        g_threads[slot] = t;
        t->slot  = slot;
        t->state = T_READY;
        if (t->proc) t->proc->threads++;
        RestoreFlags(f);
        return true;
    }
    RestoreFlags(f);
    return false;
}

Thread* Thread_CreateKernel(const char* name, void (*fn)(void*), void* arg) {
    Thread* t = NewThread(name, NULL);
    if (!t) return NULL;

    // Context_Switch frame: r15 r14 r13 r12 rbx rbp ret. After the ret, RSP == kstackTop
    // (16-byte aligned) which is what KernelThreadStart's `call` needs.
    uint64_t* sp = (uint64_t*)(t->kstackTop - 7 * 8);
    for (int i = 0; i < 7; i++) sp[i] = 0;
    sp[3] = (uint64_t) arg;
    sp[4] = (uint64_t) fn;
    sp[6] = (uint64_t) KernelThreadStart;
    t->ksp = (uint64_t) sp;

    if (!Publish(t)) { FreeThread(t); return NULL; }
    return t;
}

// The new thread's kernel stack is prepared so that the first Context_Switch "returns" into
// IntExit with a TrapFrame on top: pop registers, swapgs, iretq into ring 3.
static Thread* Thread_CreateUser(Process* p, uint64_t entry, uint64_t userStackTop, uint64_t arg) {
    Thread* t = NewThread(p->name, p);
    if (!t) return NULL;

    TrapFrame* tf = (TrapFrame*)(t->kstackTop - sizeof(TrapFrame));
    MEM_Set(tf, 0, sizeof(*tf));
    // default x87 control word
    uint16_t fcw = 0x037F;
    // default MXCSR
    uint32_t mxcsr = 0x1F80;
    MEM_Copy(tf->fpu, &fcw, sizeof(fcw));
    MEM_Copy(tf->fpu + 24, &mxcsr, sizeof(mxcsr));
    tf->rip    = entry;
    tf->cs     = GDT_USER_CS;
    // IF
    tf->rflags = 0x202;
    tf->rsp    = userStackTop;
    tf->ss     = GDT_USER_DS;
    tf->rdi    = arg;

    uint64_t* sp = (uint64_t*)((uint64_t) tf - 7 * 8);
    for (int i = 0; i < 6; i++) sp[i] = 0;
    sp[6] = (uint64_t) IntExit;
    t->ksp = (uint64_t) sp;

    if (!Publish(t)) { FreeThread(t); return NULL; }
    return t;
}

static void DestroyProcess(Process* p) {
    if (p->as) AS_Destroy(p->as);
    MEM_Free(p);
}

static Process* NewProcess(const char* name) {
    Process* p = MEM_Malloc(sizeof(Process));
    if (!p) return NULL;
    MEM_Set(p, 0, sizeof(Process));
    p->pid = g_nextPid++;
    Str_Copy(p->name, name, sizeof(p->name));
    p->mmapNext = UVM_MMAP_BASE;
    p->as = AS_Create();
    if (!p->as) { MEM_Free(p); return NULL; }
    return p;
}

Process* Proc_SpawnFlat(const char* name, const void* image, uint64_t len) {
    Process* p = NewProcess(name);
    if (!p) return NULL;

    uint64_t pages = (len + MEM_FRAME_SIZE - 1) / MEM_FRAME_SIZE;
    if (pages == 0 || pages > 256 ||
        !AS_AllocPages(p->as, AS_USER_BASE, pages, VMM_EXEC) ||
        !AS_CopyToUser(p->as, AS_USER_BASE, image, len) ||
        !AS_AllocPages(p->as, USER_STACK_BASE, USER_STACK_PAGES, VMM_WRITE) ||
        !Thread_CreateUser(p, AS_USER_BASE, USER_STACK_BASE + USER_STACK_PAGES * MEM_FRAME_SIZE, 0)) {
        DestroyProcess(p);
        return NULL;
    }
    return p;
}

Process* Proc_SpawnElf(const char* name, const void* image, uint64_t size, uint64_t arg) {
    Process* p = NewProcess(name);
    if (!p) { Klog("spawn %s: out of memory", name); return NULL; }

    uint64_t entry;
    const char* err = ELF_Load(p->as, image, size, &entry);
    if (err) {
        Klog("spawn %s: %s", name, err);
        DestroyProcess(p);
        return NULL;
    }
    if (!AS_AllocPages(p->as, UVM_STACK_TOP - UVM_STACK_PAGES * MEM_FRAME_SIZE, UVM_STACK_PAGES, VMM_WRITE) ||
        !Thread_CreateUser(p, entry, UVM_STACK_TOP, arg)) {
        Klog("spawn %s: cannot create stack/thread", name);
        DestroyProcess(p);
        return NULL;
    }
    return p;
}

Process* Proc_CreateSuspended(const char* name) {
    Process* p = NewProcess(name);
    if (!p) return NULL;
    Thread* t = NULL;
    if (AS_AllocPages(p->as, UVM_STACK_TOP - UVM_STACK_PAGES * MEM_FRAME_SIZE, UVM_STACK_PAGES, VMM_WRITE))
        t = Thread_CreateUser(p, 0, UVM_STACK_TOP, 0);
    if (!t) { DestroyProcess(p); return NULL; }
    t->state = T_BLOCKED;
    return p;
}

bool Proc_Start(uint32_t pid, uint64_t entry, uint64_t arg) {
    for (uint32_t i = 0; i < MAX_THREADS; i++) {
        Thread* t = g_threads[i];
        if (!t || !t->proc || t->proc->pid != pid || t->state != T_BLOCKED) continue;
        TrapFrame* tf = (TrapFrame*)(t->kstackTop - sizeof(TrapFrame));
        tf->rip = entry;
        tf->rdi = arg;
        t->state = T_READY;
        return true;
    }
    return false;
}

void Sched_Reap(void) {
    if (!g_ready) return;
    uint64_t f = SaveFlagsAndCli();
    for (uint32_t i = 1; i < MAX_THREADS; i++) {
        Thread* t = g_threads[i];
        if (!t || t->state != T_DEAD || t == g_current) continue;

        g_threads[i] = NULL;
        Process* p = t->proc;
        FreeThread(t);
        if (p && --p->threads == 0) {
            Klog("process %u (%s) exited", p->pid, p->name);
            Ipc_ProcessCleanup(p);
            DestroyProcess(p);
        }
    }
    RestoreFlags(f);
}
