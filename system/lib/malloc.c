#include "../gonj.h"

// First-fit allocator over pages from gonj_map. Blocks are 16-byte aligned; free blocks merge
// with address-adjacent free neighbours.

typedef struct Block {
    size_t        size;         // payload bytes
    struct Block* next;
    struct Block* prev;
    size_t        free;
} Block;                        // 32 bytes

#define CHUNK_MIN (128 * 1024)
#define MAX_ALLOC (1UL << 30)

static Block* g_head;
static Block* g_tail;

static Block* Grow(size_t need) {
    size_t bytes = need + sizeof(Block);
    if (bytes < CHUNK_MIN) bytes = CHUNK_MIN;
    bytes = (bytes + 4095) & ~(size_t) 4095;
    uint8_t* mem = gonj_map(bytes);
    if (!mem) return NULL;

    Block* b = (Block*) mem;
    b->size = bytes - sizeof(Block);
    b->free = 1;
    b->next = NULL;
    b->prev = g_tail;
    if (g_tail) g_tail->next = b; else g_head = b;
    g_tail = b;
    return b;
}

void* malloc(size_t n) {
    if (n == 0) n = 1;
    if (n > MAX_ALLOC) return NULL;
    n = (n + 15) & ~(size_t) 15;

    for (;;) {
        for (Block* b = g_head; b; b = b->next) {
            if (!b->free || b->size < n) continue;
            if (b->size >= n + sizeof(Block) + 16) {        // split
                Block* rest = (Block*)((uint8_t*)(b + 1) + n);
                rest->size = b->size - n - sizeof(Block);
                rest->free = 1;
                rest->next = b->next;
                rest->prev = b;
                if (b->next) b->next->prev = rest; else g_tail = rest;
                b->next = rest;
                b->size = n;
            }
            b->free = 0;
            return b + 1;
        }
        if (!Grow(n)) return NULL;
    }
}

static int Adjacent(Block* a, Block* b) {
    return a && b && (uint8_t*)(a + 1) + a->size == (uint8_t*) b;
}

void free(void* p) {
    if (!p) return;
    Block* b = (Block*) p - 1;
    if (b->free) return;                                    // double free: ignore
    b->free = 1;

    if (b->next && b->next->free && Adjacent(b, b->next)) {
        b->size += sizeof(Block) + b->next->size;
        b->next = b->next->next;
        if (b->next) b->next->prev = b; else g_tail = b;
    }
    if (b->prev && b->prev->free && Adjacent(b->prev, b)) {
        Block* a = b->prev;
        a->size += sizeof(Block) + b->size;
        a->next = b->next;
        if (a->next) a->next->prev = a; else g_tail = a;
    }
}

void* calloc(size_t n, size_t size) {
    if (size && n > MAX_ALLOC / size) return NULL;
    void* p = malloc(n * size);
    if (p) memset(p, 0, n * size);
    return p;
}

void* realloc(void* p, size_t n) {
    if (!p) return malloc(n);
    if (n == 0) { free(p); return NULL; }
    Block* b = (Block*) p - 1;
    if (b->size >= n) return p;
    void* q = malloc(n);
    if (!q) return NULL;
    memcpy(q, p, b->size);
    free(p);
    return q;
}
