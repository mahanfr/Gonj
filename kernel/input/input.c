#include "input.h"

#define INPUT_QUEUE_SIZE  128
#define INPUT_FOCUS_DEPTH 8
#define RFLAGS_IF         (1ULL << 9)

static KeyEvent   g_queue[INPUT_QUEUE_SIZE];
static uint32_t   g_head;
static uint32_t   g_tail;
static InputOwner g_focus[INPUT_FOCUS_DEPTH];
static uint32_t   g_focusTop;

static uint64_t SaveFlagsAndCli(void) {
    uint64_t flags;
    asm volatile("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    return flags;
}

static void RestoreFlags(uint64_t flags) {
    if (flags & RFLAGS_IF) asm volatile("sti" : : : "memory");
}

// Safe from IRQ and from the main loop. When the queue is full the oldest
// event is dropped.
void INPUT_Push(KeyEvent e) {
    uint64_t f = SaveFlagsAndCli();
    if (g_head - g_tail == INPUT_QUEUE_SIZE) g_tail++;
    g_queue[g_head++ & (INPUT_QUEUE_SIZE - 1)] = e;
    RestoreFlags(f);
}

bool INPUT_Pop(InputOwner who, KeyEvent* out) {
    if (who != INPUT_GetFocus()) return false;
    uint64_t f = SaveFlagsAndCli();
    bool ok = g_head != g_tail;
    if (ok) *out = g_queue[g_tail++ & (INPUT_QUEUE_SIZE - 1)];
    RestoreFlags(f);
    return ok;
}

void INPUT_Flush(void) {
    uint64_t f = SaveFlagsAndCli();
    g_tail = g_head;
    RestoreFlags(f);
}

void INPUT_PushFocus(InputOwner who) {
    if (g_focusTop < INPUT_FOCUS_DEPTH) g_focus[g_focusTop++] = who;
}

void INPUT_PopFocus(void) {
    if (g_focusTop) g_focusTop--;
}

InputOwner INPUT_GetFocus(void) {
    return g_focusTop ? g_focus[g_focusTop - 1] : INPUT_OWNER_NONE;
}
