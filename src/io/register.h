#ifndef IO_REGISTER_HEADER
#define IO_REGISTER_HEADER

#include <stdint.h>
#include "../apic/apic.h"
#include "../scheduling/pit.h"

inline uint32_t Rd32(volatile uint8_t* base, uint32_t off) {
    return *(volatile uint32_t*)(base + off);
}
inline void Wr32(volatile uint8_t* base, uint32_t off, uint32_t v) {
    *(volatile uint32_t*)(base + off) = v;
}
inline void Wr64(volatile uint8_t* base, uint32_t off, uint64_t v) {
    Wr32(base, off, (uint32_t) v);
    Wr32(base, off + 4, (uint32_t)(v >> 32));
}
inline void Barrier(void) { asm volatile("" ::: "memory"); }

void DelayMs(uint64_t ms);
bool WaitReg(volatile uint8_t* base, uint32_t off, uint32_t mask, uint32_t want, uint32_t timeoutMs);

#endif // !IO_REGISTER_HEADER
