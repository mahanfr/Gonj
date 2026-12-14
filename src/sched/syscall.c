#include "syscall.h"
#include <stddef.h>
#include <stdint.h>
#include "sched.h"
#include "../cpu/msr.h"
#include "../cpu/percpu.h"
#include "../gdt/gdt.h"
#include "../graphics/terminal.h"
#include "../paging/address_space.h"

#define MSR_EFER   0xC0000080u
#define MSR_STAR   0xC0000081u
#define MSR_LSTAR  0xC0000082u
#define MSR_SFMASK 0xC0000084u

// RFLAGS bits SYSCALL clears on entry (and we scrub on return): TF, DF, NT, AC, IOPL
#define RFLAGS_SCRUB 0x47500ULL

// isr.s addresses PerCpu through %gs:16 and %gs:24
_Static_assert(offsetof(PerCpu, kernelStack) == 16, "PerCpu.kernelStack (isr.s)");
_Static_assert(offsetof(PerCpu, userRsp)     == 24, "PerCpu.userRsp (isr.s)");

extern void SyscallEntry(void);

void Syscall_Init(void) {
    MSR_Write(MSR_EFER, MSR_Read(MSR_EFER) | 1u);                                   // SCE
    // SYSCALL: CS = STAR[47:32] = kernel code, SS = that + 8.
    // SYSRET (unused, we leave through iretq): SS = STAR[63:48] + 8, CS = STAR[63:48] + 16.
    MSR_Write(MSR_STAR, ((uint64_t) 0x10 << 48) | ((uint64_t) GDT_KERNEL_CS << 32));
    MSR_Write(MSR_LSTAR, (uint64_t) SyscallEntry);
    MSR_Write(MSR_SFMASK, 0x47700);                                                 // IF TF DF NT AC IOPL
}

static uint64_t SysLog(uint64_t ptr, uint64_t len) {
    Process* p = Proc_Current();
    if (!p) return (uint64_t) -1;
    if (len > 255) len = 255;

    char buf[256];
    if (!AS_CopyFromUser(p->as, ptr, buf, len)) return (uint64_t) -1;
    if (len && buf[len - 1] == '\n') len--;
    buf[len] = 0;
    for (uint64_t i = 0; i < len; i++)
        if ((unsigned char) buf[i] < 0x20 || (unsigned char) buf[i] > 0x7E) buf[i] = '?';

    print("[%s:%u] %s\n", p->name, p->pid, buf);
    return 0;
}

void SyscallDispatch(TrapFrame* tf) {
    uint64_t result = (uint64_t) -1;
    switch (tf->rax) {
        case SYS_LOG:
            result = SysLog(tf->rdi, tf->rsi);
            break;
        case SYS_YIELD:  Sched_Yield();        result = 0; break;
        case SYS_SLEEP:  Sched_Sleep(tf->rdi); result = 0; break;
        case SYS_EXIT:   Thread_Exit();                    break;
        case SYS_GETPID:
            result = Proc_Current() ? Proc_Current()->pid : 0;
            break;
        default: break;
    }

    tf->rax = result;
    // user always returns with IF=1, IOPL=0
    tf->rflags = (tf->rflags | (1ULL << 9)) & ~RFLAGS_SCRUB;
}
