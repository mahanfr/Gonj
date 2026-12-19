#include "heap.h"
#include "../paging/page_frame_allocator.h"
#include "../paging/page_table_manager.h"
#include <stdbool.h>
#include <stdint.h>
#include "../memory.h"

static void* g_HeapStart;
static void* g_HeapEnd;
static HeapSegHdr* g_LastHdr;

// Maps pageCount frames at heapAddress and turns the whole region into a
// single free heap segment.
void MEM_InitializeHeap(void *heapAddress, size_t pageCount) {
    void* pos = heapAddress;

    for(size_t i = 0; i < pageCount; i++){
        PTM_MapMemory(pos, PFA_RequestPage());
        pos = (void*) ((size_t) pos + MEM_FRAME_SIZE);
    }

    size_t heapLenght = pageCount * MEM_FRAME_SIZE;
    g_HeapStart = heapAddress;
    g_HeapEnd = (void*)((size_t)heapAddress + heapLenght);
    HeapSegHdr* startSeg = (HeapSegHdr*)heapAddress;
    startSeg->lenght = heapLenght - sizeof(HeapSegHdr);
    startSeg->next = NULL;
    startSeg->last = NULL;
    startSeg->free = true;
    g_LastHdr = startSeg;
}

// Checks if heap memory is initialized
bool MEM_IsInitialized() { return g_LastHdr != NULL; }

// Marks a block free and merges it with the neighbouring free segments.
void MEM_Free(void* addr) {
    HeapSegHdr* segment = (HeapSegHdr*) addr - 1;
    segment->free = true;
    MEM_HeapSegHdrCombineForward(segment);
    MEM_HeapSegHdrCombineBackward(segment);
}

// Rounds the request up to 16 bytes and first-fits a free segment,
// splitting it, or expands the heap and retries when none is large enough.
void* MEM_Malloc(size_t size) {
    if(size % 0x10 > 0) {
        size -= (size % 0x10);
        size += 0x10;
    }

    if (size == 0) return NULL;

    HeapSegHdr* currentSeg = (HeapSegHdr*) g_HeapStart;
    while (true) {
        if(currentSeg->free) {
            if(currentSeg->lenght > size) {
                MEM_HeapSegHdrSplit(currentSeg, size);
                currentSeg->free = false;
                return (void*)((uint64_t)currentSeg + sizeof(HeapSegHdr));
            }
            if (currentSeg->lenght == size) {
                currentSeg->free = false;
                return (void*)((uint64_t)currentSeg + sizeof(HeapSegHdr));
            }
        }
        if(currentSeg->next == NULL) break;
        currentSeg = currentSeg->next;
    }
    MEM_ExpandHeap(size);
    return MEM_Malloc(size);
}

// Maps enough new frames to satisfy lenght and appends them as a free
// segment, then merges it with the previous segment when possible.
void MEM_ExpandHeap(size_t lenght) {
    if(lenght % MEM_FRAME_SIZE) {
        lenght -= lenght % MEM_FRAME_SIZE;
        lenght += MEM_FRAME_SIZE;
    }

    size_t pageCount = lenght / MEM_FRAME_SIZE;
    HeapSegHdr* newSegment = (HeapSegHdr*) g_HeapEnd;
    for(size_t i=0; i< pageCount; i++) {
        PTM_MapMemory(g_HeapEnd, PFA_RequestPage());
        g_HeapEnd = (void*)((size_t) g_HeapEnd + MEM_FRAME_SIZE);
    }

    newSegment->free = true;
    newSegment->last = g_LastHdr;
    g_LastHdr->next = newSegment;
    g_LastHdr = newSegment;
    newSegment->next = NULL;
    newSegment->lenght = lenght - sizeof(HeapSegHdr);
    MEM_HeapSegHdrCombineBackward(newSegment);
}

// Splits a segment so the first part has the given length and the new
// remainder keeps the original links and free flag.
HeapSegHdr* MEM_HeapSegHdrSplit(HeapSegHdr* h, size_t len) {
    if (h->lenght < len + sizeof(HeapSegHdr) + 0x10) return NULL;
    HeapSegHdr* n = (HeapSegHdr*)((size_t)h + sizeof(HeapSegHdr) + len);
    n->lenght = h->lenght - len - sizeof(HeapSegHdr);
    n->free = h->free; n->last = h; n->next = h->next;
    if (h->next) h->next->last = n;
    h->next = n; h->lenght = len;
    if (g_LastHdr == h) g_LastHdr = n;
    return n;
}

// Merges a free segment with its immediate successor, keeping the header
// and link pointers in sync.
void MEM_HeapSegHdrCombineForward(HeapSegHdr* hshdr) {
    if (hshdr->next == NULL) return;
    if (!hshdr->free || !hshdr->next->free) return;

    if (hshdr->next == g_LastHdr) g_LastHdr = hshdr;

    if (hshdr->next->next != NULL) {
        hshdr->next->next->last = hshdr;
    }
    hshdr->lenght += hshdr->next->lenght + sizeof(HeapSegHdr);
    hshdr->next = hshdr->next->next;
}

// Merges a segment with its predecessor when that predecessor is free.
void MEM_HeapSegHdrCombineBackward(HeapSegHdr *hshdr) {
    if (hshdr->last != NULL && hshdr->last->free)
        MEM_HeapSegHdrCombineForward(hshdr->last);
}
