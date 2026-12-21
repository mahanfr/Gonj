#include "hw.h"
#include <stdbool.h>
#include "ipc.h"
#include "../apic/apic.h"
#include "../apic/ioapic.h"
#include "../memory.h"
#include "../paging/address_space.h"
#include "../paging/page_frame_allocator.h"
#include "../paging/page_table_manager.h"
#include "shm.h"

// Same rules as ipc.c: syscalls run with IF=0, and the IRQ path only touches slots that
// were filled completely before the line was unmasked.

// 256 MiB, enough for a full ECAM
#define MAX_MAP_PAGES   65536
// the interrupt controllers stay with the kernel
#define LAPIC_IOAPIC_LO 0xFEC00000ULL
#define LAPIC_IOAPIC_HI 0xFEF00000ULL

typedef struct {
    bool     used, msi;
    uint32_t pid, gsi;
    uint64_t bits;
    Cap      ep;
} IrqSlot;

static IrqSlot g_irq[HW_IRQ_SLOTS];
static const EFIMemoryDescriptor* g_map;
static uint64_t g_mapEntries, g_mapDescSize;

void Hw_Init(const UEFIBootData* boot) {
    g_map = boot->mMap;
    g_mapEntries = boot->mMapEntries;
    g_mapDescSize = boot->mMapDescSize;
}

static bool IsRamType(uint32_t t) { return (t >= 1 && t <= 10) || t == 14; }

// Memory the kernel manages (or that firmware tables live in) can never be mapped
// as "device memory", otherwise MMIO_MAP would be a way around everything else.
static bool Forbidden(uint64_t start, uint64_t end) {
    if (start < LAPIC_IOAPIC_HI && end > LAPIC_IOAPIC_LO) return true;
    for (uint64_t i = 0; i < g_mapEntries; i++) {
        const EFIMemoryDescriptor* d = (const EFIMemoryDescriptor*)((const uint8_t*) g_map + i * g_mapDescSize);
        if (!IsRamType(d->type)) continue;
        uint64_t s = (uint64_t) d->physAddr, e = s + d->numPages * MEM_FRAME_SIZE;
        if (start < e && end > s) return true;
    }
    return false;
}

void Hw_GrantRoot(Process* p) {
    Cap mmio = { .type = CAP_MMIO,   .rights = R_USE | R_DUP, .base = 0, .size = 1ULL << 48 };
    Cap io   = { .type = CAP_IOPORT, .rights = R_USE | R_DUP, .base = 0, .size = 0x10000 };
    Cap gsi  = { .type = CAP_IRQ,    .rights = R_USE | R_DUP, .id = 0, .base = 0, .size = 256 };
    Cap msi  = { .type = CAP_IRQ,    .rights = R_USE | R_DUP, .id = 1, .base = 0, .size = HW_IRQ_SLOTS };
    Cap dma  = { .type = CAP_DMA,    .rights = R_USE | R_DUP, .base = 0, .size = 1ULL << 20 };
    (void) Ipc_CapInstall(p, mmio);
    (void) Ipc_CapInstall(p, io);
    (void) Ipc_CapInstall(p, gsi);
    (void) Ipc_CapInstall(p, msi);
    (void) Ipc_CapInstall(p, dma);
}

uint64_t Hw_UserReserve(Process* p, uint64_t pages) {
    if (p->mmapNext + (pages + 1) * MEM_FRAME_SIZE > AS_USER_END - 0x100000000ULL) return 0;
    uint64_t va = p->mmapNext;
    p->mmapNext += (pages + 1) * MEM_FRAME_SIZE;
    return va;
}

void Hw_UnmapRange(Process* p, uint64_t va, uint64_t pages) {
    for (uint64_t i = 0; i < pages; i++)
        (void) PTM_UnmapPageIn(p->as->pml4, (void*)(va + i * MEM_FRAME_SIZE), NULL);
}

bool Hw_MapRange(Process* p, uint64_t va, uint64_t phys, uint64_t pages, uint32_t flags) {
    for (uint64_t i = 0; i < pages; i++) {
        if (!AS_Map(p->as, va + i * MEM_FRAME_SIZE, phys + i * MEM_FRAME_SIZE, flags)) {
            Hw_UnmapRange(p, va, i);
            return false;
        }
    }
    return true;
}

static int64_t MmioMap(Process* p, TrapFrame* tf) {
    int64_t err;
    Cap* c = Ipc_CapGet(p, tf->rdi, CAP_MMIO, R_USE, &err);
    if (!c) return err;
    uint64_t off = tf->rsi, size = tf->rdx;
    if (size == 0 || off > c->size || size > c->size - off) return E_INVAL;

    uint64_t phys = c->base + off;
    uint64_t start = phys & ~(uint64_t)(MEM_FRAME_SIZE - 1);
    uint64_t end = (phys + size + MEM_FRAME_SIZE - 1) & ~(uint64_t)(MEM_FRAME_SIZE - 1);
    uint64_t pages = (end - start) / MEM_FRAME_SIZE;
    if (end <= start || pages > MAX_MAP_PAGES) return E_INVAL;
    if (Forbidden(start, end)) return E_RIGHTS;

    uint64_t va = Hw_UserReserve(p, pages);
    if (!va) return E_NOMEM;
    uint32_t flags = VMM_WRITE | (c->id == 1 ? VMM_WRITETHROUGH : VMM_NOCACHE);
    if (!Hw_MapRange(p, va, start, pages, flags)) return E_NOMEM;
    return (int64_t)(va + (phys - start));
}

static int64_t DmaAlloc(Process* p, TrapFrame* tf) {
    int64_t err;
    Cap* c = Ipc_CapGet(p, tf->rdi, CAP_DMA, R_USE, &err);
    if (!c) return err;
    uint64_t size = tf->rsi;
    if (size == 0 || size > c->size * MEM_FRAME_SIZE) return E_INVAL;
    uint64_t pages = (size + MEM_FRAME_SIZE - 1) / MEM_FRAME_SIZE;
    if (p->dmaPages + pages > c->size) return E_NOMEM;

    void* phys = PFA_RequestContiguous(pages, c->base);
    if (!phys) return E_NOMEM;
    MEM_Set(phys, 0, pages * MEM_FRAME_SIZE);

    uint64_t va = Hw_UserReserve(p, pages);
    // Not VMM_OWNED on purpose: if the driver dies the device may still be writing to
    // these frames, so they are never given back (see INTEGRATE_HW.md).
    if (!va || !Hw_MapRange(p, va, (uint64_t) phys, pages, VMM_WRITE)) {
        PFA_FreePages(phys, pages);
        return E_NOMEM;
    }
    uint64_t physVal = (uint64_t) phys;
    if (!AS_CopyToUser(p->as, tf->rdx, &physVal, sizeof(physVal))) {
        Hw_UnmapRange(p, va, pages);
        PFA_FreePages(phys, pages);
        return E_INVAL;
    }
    p->dmaPages += pages;
    return (int64_t) va;
}

static inline uint32_t PortIn(uint16_t port, uint32_t width) {
    if (width == 1) { uint8_t v;  asm volatile("inb %1, %0" : "=a"(v) : "Nd"(port)); return v; }
    if (width == 2) { uint16_t v; asm volatile("inw %1, %0" : "=a"(v) : "Nd"(port)); return v; }
    uint32_t v; asm volatile("inl %1, %0" : "=a"(v) : "Nd"(port)); return v;
}

static inline void PortOut(uint16_t port, uint32_t width, uint32_t value) {
    if (width == 1)      asm volatile("outb %0, %1" : : "a"((uint8_t) value),  "Nd"(port));
    else if (width == 2) asm volatile("outw %0, %1" : : "a"((uint16_t) value), "Nd"(port));
    else                 asm volatile("outl %0, %1" : : "a"(value),            "Nd"(port));
}

static int64_t PortCheck(Process* p, uint64_t h, uint64_t port, uint64_t width) {
    int64_t err;
    Cap* c = Ipc_CapGet(p, h, CAP_IOPORT, R_USE, &err);
    if (!c) return err;
    if (width != 1 && width != 2 && width != 4) return E_INVAL;
    if (port < c->base || port + width > c->base + c->size) return E_RIGHTS;
    return 0;
}

static IrqSlot* FreeSlot(uint32_t* index) {
    for (uint32_t i = 0; i < HW_IRQ_SLOTS; i++)
        if (!g_irq[i].used) { *index = i; return &g_irq[i]; }
    return NULL;
}

static void ReleaseSlot(IrqSlot* s) {
    if (!s->used) return;
    s->used = false;
    if (!s->msi) IOAPIC_SetMask(s->gsi, true);
    Ipc_CapDrop(&s->ep);
}

static int64_t IrqBind(Process* p, TrapFrame* tf, bool msi) {
    int64_t err;
    Cap* c = Ipc_CapGet(p, tf->rdi, CAP_IRQ, R_USE, &err);
    if (!c) return err;
    Cap* ep = Ipc_CapGet(p, tf->rsi, CAP_ENDPOINT, R_SEND, &err);
    if (!ep) return err;
    uint64_t bits = tf->rdx;
    if (!bits) return E_INVAL;

    uint32_t gsi = 0;
    if (msi) {
        if (c->id != 1) return E_RIGHTS;
        uint64_t owned = 0;
        for (uint32_t i = 0; i < HW_IRQ_SLOTS; i++)
            if (g_irq[i].used && g_irq[i].msi && g_irq[i].pid == p->pid) owned++;
        if (owned >= c->size) return E_NOMEM;
    } else {
        // derive a single GSI first
        if (c->id != 0 || c->size != 1) return E_INVAL;
        gsi = (uint32_t) c->base;
        for (uint32_t i = 0; i < HW_IRQ_SLOTS; i++)
            if (g_irq[i].used && !g_irq[i].msi && g_irq[i].gsi == gsi) return E_INVAL;
    }

    uint32_t idx;
    IrqSlot* s = FreeSlot(&idx);
    if (!s) return E_NOMEM;

    uint32_t vector = HW_IRQ_VECTOR_BASE + idx;
    MsiInfo info = { .addr = 0xFEE00000ULL | ((uint64_t) APIC_GetId() << 12), .data = vector };
    if (msi && !AS_CopyToUser(p->as, tf->r10, &info, sizeof(info))) return E_INVAL;

    s->msi = msi; s->pid = p->pid; s->gsi = gsi; s->bits = bits;
    s->ep = *ep;
    s->ep.rights = R_SEND;
    Ipc_CapRef(&s->ep);
    s->used = true;

    if (!msi && !IOAPIC_RouteGsi(gsi, (uint8_t) vector, APIC_GetId(), (tf->r10 & 2) != 0, (tf->r10 & 1) != 0)) {
        ReleaseSlot(s);
        return E_INVAL;
    }
    return 0;
}

static int64_t IrqAck(Process* p, uint64_t h) {
    int64_t err;
    Cap* c = Ipc_CapGet(p, h, CAP_IRQ, R_USE, &err);
    if (!c) return err;
    if (c->id != 0 || c->size != 1) return E_INVAL;
    for (uint32_t i = 0; i < HW_IRQ_SLOTS; i++) {
        IrqSlot* s = &g_irq[i];
        if (s->used && !s->msi && s->pid == p->pid && s->gsi == (uint32_t) c->base) {
            IOAPIC_SetMask(s->gsi, false);
            return 0;
        }
    }
    return E_INVAL;
}

// Interrupt context, IF=0. Level lines are masked here and unmasked by IRQ_ACK, otherwise
// they would fire again as soon as we send the EOI. A masked edge can be lost, so a driver
// should look at the device after IRQ_ACK instead of trusting every edge to arrive.
void Hw_IrqFire(uint32_t slot) {
    if (slot < HW_IRQ_SLOTS && g_irq[slot].used) {
        IrqSlot* s = &g_irq[slot];
        if (!s->msi) IOAPIC_SetMask(s->gsi, true);
        APIC_EndOfInterrupt();
        Ipc_Signal(s->ep.ep, s->bits);
        return;
    }
    APIC_EndOfInterrupt();
}

void Hw_ProcessCleanup(Process* p) {
    for (uint32_t i = 0; i < HW_IRQ_SLOTS; i++)
        if (g_irq[i].used && g_irq[i].pid == p->pid) ReleaseSlot(&g_irq[i]);
}

static int64_t Derive(Process* p, TrapFrame* tf) {
    // a = highest address, b = pages
    uint64_t h = tf->rdi, a = tf->rsi, b = tf->rdx;
    if (h >= CAP_SLOTS) return E_BADH;
    Cap parent = p->caps[h];
    if (parent.type < CAP_MMIO || parent.type > CAP_DMA) return E_BADH;
    if (!(parent.rights & R_DUP)) return E_RIGHTS;
    if (!Ipc_HasFreeSlot(p)) return E_NOMEM;

    Cap c = parent;
    c.rights = parent.rights & (uint8_t) tf->r10;
    if (b == 0 || b > parent.size) return E_INVAL;

    if (parent.type == CAP_DMA) {
        if (parent.base != 0 && (a == 0 || a > parent.base)) return E_RIGHTS;
        c.base = a;
        c.size = b;
    } else if (parent.type == CAP_IRQ && parent.id == 1) {
        if (a != 0) return E_INVAL;
        c.size = b;
    } else {
        if (a > parent.size - b) return E_INVAL;
        c.base = parent.base + a;
        c.size = b;
    }
    return Ipc_CapInstall(p, c);
}

int64_t Hw_Syscall(TrapFrame* tf) {
    Process* p = Proc_Current();
    if (!p) return E_INVAL;
    int64_t r;

    switch (tf->rax) {
    case SYS_MMIO_MAP:  return MmioMap(p, tf);
    case SYS_DMA_ALLOC: return DmaAlloc(p, tf);
    case SYS_IO_IN:
        if ((r = PortCheck(p, tf->rdi, tf->rsi, tf->rdx)) != 0) return r;
        return PortIn((uint16_t) tf->rsi, (uint32_t) tf->rdx);
    case SYS_IO_OUT:
        if ((r = PortCheck(p, tf->rdi, tf->rsi, tf->rdx)) != 0) return r;
        PortOut((uint16_t) tf->rsi, (uint32_t) tf->rdx, (uint32_t) tf->r10);
        return 0;
    case SYS_IRQ_BIND:  return IrqBind(p, tf, false);
    case SYS_IRQ_MSI:   return IrqBind(p, tf, true);
    case SYS_IRQ_ACK:   return IrqAck(p, tf->rdi);
    case SYS_DERIVE:    return Derive(p, tf);
    default:            return Shm_Syscall(tf);
    }
}
