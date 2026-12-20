#ifndef IPC_CONSOLE_HEADER
#define IPC_CONSOLE_HEADER

#include "../interrupts/trapframe.h"
#include "../sched/sched.h"

// Temporary: the framebuffer terminal and the keyboard queue still live in the kernel (USB is
// not a user-space driver yet), so the shell gets them through a capability. When the xHCI
// driver and a terminal server move out, this file goes away and the shell talks to them
// over IPC instead.
//   R_USE  write text      R_RECV  read keys
#define SYS_CONSOLE_WRITE 30   // (console, ptr, len)  -> len. \n \b \t as usual, \f clears the screen
#define SYS_CONSOLE_READ  31   // (console)            -> 0 if no key, else 0x10000 | char << 8 | modifiers
#define SYS_CONSOLE_INFO  32   // (console)            -> columns << 16 | rows usable for text

int64_t Console_Syscall(TrapFrame* tf);
// Gives the process a console capability and switches the kernel shell off.
void    Console_GrantRoot(Process* p);
bool    Console_Claimed(void);

#endif
