#include "address_space.h"
#include "page_frame_allocator.h"
#include "page_table_manager.h"
#include "../memory.h"
#include "../memory/heap.h"
#include <stddef.h>

#define KERNEL_HEAP_SLOT   32
#define KERNEL_MMIO_FIRST  64
#define KERNEL_MMIO_LAST   95

static AddressSpace  g_kernelAS;
static AddressSpace* g_current = &g_kernelAS;

static bool InUserRange(uint64_t va, uint64_t len) {
    if (va < AS_USER_BASE || va >= AS_USER_END) return false;
    return len <= AS_USER_END - va;
}

bool AS_InitKernel(void) {
    g_kernelAS.pml4 = PTM_GetRoot();
    if (g_kernelAS.pml4 == NULL) return false;
    if (!PTM_EnsureTopSlot(g_kernelAS.pml4, KERNEL_HEAP_SLOT)) return false;
    for (uint64_t s = KERNEL_MMIO_FIRST; s <= KERNEL_MMIO_LAST; s++)
        if (!PTM_EnsureTopSlot(g_kernelAS.pml4, s)) return false;
    return true;
}

AddressSpace* AS_Kernel(void)  { return &g_kernelAS; }
AddressSpace* AS_Current(void) { return g_current; }

AddressSpace* AS_Create(void) {
    if (g_kernelAS.pml4 == NULL) return NULL;

    AddressSpace* as = MEM_Malloc(sizeof(AddressSpace));
    if (!as) return NULL;
    PageTable* pml4 = (PageTable*) PFA_RequestPage();
    if (!pml4) { MEM_Free(as); return NULL; }
    MEM_Set(pml4, 0, MEM_FRAME_SIZE);

    // share every kernel slot, leave the user slots empty
    for (uint64_t i = 0; i < 512; i++) {
        if (i >= AS_USER_FIRST_SLOT && i <= AS_USER_LAST_SLOT) continue;
        pml4->entries[i] = g_kernelAS.pml4->entries[i];
    }
    as->pml4 = pml4;
    return as;
}

// level 3 = PDPT, 2 = PD, 1 = PT (its entries are the leaf pages)
static void FreeTree(PageTable* t, int level) {
    for (uint64_t i = 0; i < 512; i++) {
        PageDirEntry e = t->entries[i];
        if (!PDE_GetFlag(&e, PT_PRESENT)) continue;
        uint64_t phys = PDE_GetAddress(&e) << 12;
        if (level == 1) {
            if (PDE_GetFlag(&e, PT_ACCESS0)) PFA_FreePage((void*) phys);
        } else if (!PDE_GetFlag(&e, PT_LARGEPAGES)) {
            FreeTree((PageTable*) phys, level - 1);
        }
    }
    PFA_FreePage(t);
}

void AS_Destroy(AddressSpace* as) {
    if (!as || as == &g_kernelAS) return;
    if (g_current == as) AS_Switch(&g_kernelAS);

    for (uint64_t s = AS_USER_FIRST_SLOT; s <= AS_USER_LAST_SLOT; s++) {
        PageDirEntry e = as->pml4->entries[s];
        if (PDE_GetFlag(&e, PT_PRESENT)) FreeTree((PageTable*)(PDE_GetAddress(&e) << 12), 3);
    }
    PFA_FreePage(as->pml4);
    MEM_Free(as);
}

void AS_Switch(AddressSpace* as) {
    asm volatile("mov %0, %%cr3" : : "r"((uint64_t) as->pml4) : "memory");
    g_current = as;
}

bool AS_Map(AddressSpace* as, uint64_t virt, uint64_t phys, uint32_t flags) {
    if (as == &g_kernelAS) return false;
    if ((virt | phys) & (MEM_FRAME_SIZE - 1)) return false;
    if (!InUserRange(virt, MEM_FRAME_SIZE)) return false;
    if ((flags & VMM_WRITE) && (flags & VMM_EXEC)) return false;

    uint64_t existing;
    if (PTM_GetPhysicalIn(as->pml4, (void*) virt, &existing)) return false;
    return PTM_MapIn(as->pml4, (void*) virt, (void*) phys, flags | VMM_USER);
}

bool AS_AllocPages(AddressSpace* as, uint64_t virt, uint64_t pages, uint32_t flags) {
    if (pages == 0 || pages > (AS_USER_END - AS_USER_BASE) / MEM_FRAME_SIZE) return false;
    if (!InUserRange(virt, pages * MEM_FRAME_SIZE)) return false;

    uint64_t i = 0;
    for (; i < pages; i++) {
        void* frame = PFA_RequestPage();
        if (!frame) break;
        MEM_Set(frame, 0, MEM_FRAME_SIZE);
        if (!AS_Map(as, virt + i * MEM_FRAME_SIZE, (uint64_t) frame, flags | VMM_OWNED)) {
            PFA_FreePage(frame);
            break;
        }
    }
    if (i == pages) return true;

    while (i--) {
        void* phys;
        if (PTM_UnmapPageIn(as->pml4, (void*)(virt + i * MEM_FRAME_SIZE), &phys)) PFA_FreePage(phys);
    }
    return false;
}

bool AS_CopyTo(AddressSpace* as, uint64_t virt, const void* src, uint64_t len) {
    if (!InUserRange(virt, len)) return false;
    const uint8_t* s = (const uint8_t*) src;
    while (len) {
        uint64_t phys;
        if (!PTM_GetPhysicalIn(as->pml4, (void*) virt, &phys)) return false;
        uint64_t n = MEM_FRAME_SIZE - (virt & (MEM_FRAME_SIZE - 1));
        if (n > len) n = len;
        MEM_Copy((void*) phys, s, n);
        virt += n; s += n; len -= n;
    }
    return true;
}

bool AS_CopyToUser(AddressSpace* as, uint64_t virt, const void* src, uint64_t len) {
    if (!InUserRange(virt, len)) return false;
    const uint8_t* s = (const uint8_t*) src;
    while (len) {
        uint64_t phys;
        if (!PTM_GetUserPhysicalIn(as->pml4, (void*) virt, true, &phys)) return false;
        uint64_t n = MEM_FRAME_SIZE - (virt & (MEM_FRAME_SIZE - 1));
        if (n > len) n = len;
        MEM_Copy((void*) phys, s, n);
        virt += n; s += n; len -= n;
    }
    return true;
}

bool AS_CopyFromUser(AddressSpace* as, uint64_t virt, void* dst, uint64_t len) {
    if (!InUserRange(virt, len)) return false;
    uint8_t* d = (uint8_t*) dst;
    while (len) {
        uint64_t phys;
        if (!PTM_GetUserPhysicalIn(as->pml4, (void*) virt, false, &phys)) return false;
        uint64_t n = MEM_FRAME_SIZE - (virt & (MEM_FRAME_SIZE - 1));
        if (n > len) n = len;
        MEM_Copy(d, (const void*) phys, n);
        virt += n; d += n; len -= n;
    }
    return true;
}
