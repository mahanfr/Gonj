#ifndef IPC_HW_HEADER
#define IPC_HW_HEADER

#include "../boot/uefi_data.h"
#include "../interrupts/trapframe.h"
#include "../sched/sched.h"

// (mmio, offset, size) -> user address of the mapping
#define SYS_MMIO_MAP   19
// (dma, size, uint64_t* phys) -> user address, physical address stored in *phys
#define SYS_DMA_ALLOC  20
// (ioport, port, width 1/2/4) -> value
#define SYS_IO_IN      21
// (ioport, port, width, value)
#define SYS_IO_OUT     22
// (irq, ep, bits, flags) flags: 1 = level, 2 = active low
#define SYS_IRQ_BIND   23
// (irq) unmask the line after handling it
#define SYS_IRQ_ACK    24
// (cap, a, b, rights) smaller capability from a bigger one
#define SYS_DERIVE     25
// (irqpool, ep, bits, MsiInfo*)
#define SYS_IRQ_MSI    26

// first vector used for user-space interrupts (16 of them)
#define HW_IRQ_VECTOR_BASE 0x50
#define HW_IRQ_SLOTS       16

typedef struct { uint64_t addr; uint32_t data; uint32_t pad; } MsiInfo;

void    Hw_Init(const UEFIBootData* boot);
// handles 1..5 of init: MMIO, IOPORT, IRQ (GSIs), IRQ (MSI pool), DMA
void    Hw_GrantRoot(Process* init);
int64_t Hw_Syscall(TrapFrame* tf);
void    Hw_IrqFire(uint32_t slot);
void    Hw_ProcessCleanup(Process* p);

uint64_t Hw_UserReserve(Process* p, uint64_t pages);
bool     Hw_MapRange(Process* p, uint64_t va, uint64_t phys, uint64_t pages, uint32_t flags);
void     Hw_UnmapRange(Process* p, uint64_t va, uint64_t pages);
#endif
