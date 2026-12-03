#ifndef MEMORY_KSTACK_HEADER
#define MEMORY_KSTACK_HEADER

#include <stdint.h>

// Maps `pages` pages at virtBase + 4 KB. The page at virtBase is left unmapped (guard page).
// Returns the initial stack top (16-byte aligned) or NULL.
void* KStack_Create(uint64_t virtBase, uint64_t pages);

// Sets rsp = stackTop, then calls fn(arg). Never returns.
__attribute__((noreturn))
void KStack_SwitchAndCall(void* stackTop, void (*fn)(void*), void* arg);

#endif
