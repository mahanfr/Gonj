#include "shm.h"
#include "ipc.h"
#include "hw.h"
#include "../memory.h"
#include "../memory/heap.h"
#include "../paging/page_frame_allocator.h"
#include "../paging/page_table_manager.h"
#include "console.h"

// 16 MiB per object. TODO: a per-process quota, right now any process can create objects
// until memory runs out.
#define SHM_MAX_PAGES 4096

void Shm_Release(ShmObj* o) {
    if (--o->refs != 0) return;
    PFA_FreePages((void*) o->phys, o->pages);
    MEM_Free(o);
}

static int64_t Create(Process* p, uint64_t size) {
    if (size == 0) return E_INVAL;
    uint64_t pages = (size + MEM_FRAME_SIZE - 1) / MEM_FRAME_SIZE;
    if (pages > SHM_MAX_PAGES) return E_INVAL;
    if (!Ipc_HasFreeSlot(p)) return E_NOMEM;

    ShmObj* o = MEM_Malloc(sizeof(ShmObj));
    if (!o) return E_NOMEM;
    void* phys = PFA_RequestContiguous(pages, 0);
    if (!phys) { MEM_Free(o); return E_NOMEM; }
    MEM_Set(phys, 0, pages * MEM_FRAME_SIZE);

    // owned by the capability below
    o->refs = 1;
    o->phys = (uint64_t) phys;
    o->pages = pages;
    Cap c = { .type = CAP_MEM, .rights = R_USE | R_WRITE | R_DUP, .shm = o, .size = size };
    return Ipc_CapInstall(p, c);
}

static int64_t Map(Process* p, uint64_t h) {
    int64_t err;
    Cap* c = Ipc_CapGet(p, h, CAP_MEM, R_USE, &err);
    if (!c) return err;

    ShmMap* slot = NULL;
    for (int i = 0; i < SHM_MAPS; i++)
        if (!p->shm[i].obj) { slot = &p->shm[i]; break; }
    if (!slot) return E_NOMEM;

    ShmObj* o = c->shm;
    uint64_t va = Hw_UserReserve(p, o->pages);
    if (!va) return E_NOMEM;
    uint32_t flags = (c->rights & R_WRITE) ? VMM_WRITE : 0;
    if (!Hw_MapRange(p, va, o->phys, o->pages, flags)) return E_NOMEM;

    o->refs++;
    slot->va = va;
    slot->pages = o->pages;
    slot->obj = o;
    return (int64_t) va;
}

static int64_t Unmap(Process* p, uint64_t va) {
    for (int i = 0; i < SHM_MAPS; i++) {
        ShmMap* m = &p->shm[i];
        if (!m->obj || m->va != va) continue;
        Hw_UnmapRange(p, m->va, m->pages);
        ShmObj* o = m->obj;
        MEM_Set(m, 0, sizeof(*m));
        Shm_Release(o);
        return 0;
    }
    return E_INVAL;
}

// The address space is destroyed right after this, so only the references matter.
void Shm_ProcessCleanup(Process* p) {
    for (int i = 0; i < SHM_MAPS; i++) {
        if (!p->shm[i].obj) continue;
        ShmObj* o = p->shm[i].obj;
        MEM_Set(&p->shm[i], 0, sizeof(ShmMap));
        Shm_Release(o);
    }
}

int64_t Shm_Syscall(TrapFrame* tf) {
    Process* p = Proc_Current();
    if (!p) return E_INVAL;
    switch (tf->rax) {
    case SYS_SHM_CREATE: return Create(p, tf->rdi);
    case SYS_SHM_MAP:    return Map(p, tf->rdi);
    case SYS_SHM_UNMAP:  return Unmap(p, tf->rdi);
    default:             return Console_Syscall(tf);
    }
}
