#include "ioapic.h"
#include <stddef.h>
#include <stdint.h>
#include "../memory/vmm.h"

#define IOAPIC_MAX        8
#define OVERRIDE_MAX      16
#define IOAPIC_REG_VER    0x01
#define IOAPIC_REDIR(n)   (0x10 + 2 * (n))
#define REDIR_ACTIVE_LOW  (1u << 13)
#define REDIR_LEVEL       (1u << 15)
#define REDIR_MASKED      (1u << 16)

typedef struct {
    volatile uint32_t* regs;
    uint32_t gsiBase;
    uint32_t entries;
} IoApic;

typedef struct {
    uint8_t  source;
    uint32_t gsi;
    uint16_t flags;
} IrqOverride;

static IoApic      g_ioapics[IOAPIC_MAX];
static int         g_ioapicCount;
static IrqOverride g_overrides[OVERRIDE_MAX];
static int         g_overrideCount;

static uint32_t Read (IoApic* io, uint32_t reg)             { io->regs[0] = reg; return io->regs[4]; }
static void     Write(IoApic* io, uint32_t reg, uint32_t v) { io->regs[0] = reg; io->regs[4] = v; }

// Parses the MADT for IOAPIC and interrupt-source-override entries, maps
// each IOAPIC and masks all of its redirection entries.
bool IOAPIC_Init(const MADTHeader* madt) {
    const uint8_t* p =   (const uint8_t*) madt + sizeof(MADTHeader);
    const uint8_t* end = (const uint8_t*) madt + madt->header.lenght;

    while (p + sizeof(MADTEntryHeader) <= end) {
        const MADTEntryHeader *e = (const MADTEntryHeader*) p;
        if (e->length < sizeof(MADTEntryHeader) || p + e->length > end) break;

        if (e->type == MADT_TYPE_IOAPIC && e->length >= sizeof(MADTIoApic)
                && g_ioapicCount < IOAPIC_MAX) {
            const MADTIoApic* m = (const MADTIoApic*) e;
            volatile uint32_t* regs = VMM_MapMMIO(m->address, 0x1000);
            if (regs != NULL) {
                IoApic* io  = &g_ioapics[g_ioapicCount++];
                io->regs    = regs;
                io->gsiBase = m->gsiBase;
                io->entries = ((Read(io, IOAPIC_REG_VER) >> 16) & 0xFF) + 1;
                for (uint32_t i = 0; i < io->entries; i++) {
                    Write(io, IOAPIC_REDIR(i), REDIR_MASKED);
                }
            }
        } else if (e->type == MADT_TYPE_ISO && e->length >= sizeof(MADTIso)
                && g_overrideCount < OVERRIDE_MAX) {
            const MADTIso* o = (const MADTIso*) e;
            g_overrides[g_overrideCount].source = o->source;
            g_overrides[g_overrideCount].gsi    = o->gsi;
            g_overrides[g_overrideCount].flags  = o->flags;
            g_overrideCount++;
        }
        p += e->length;
    }
    return g_ioapicCount > 0;
}

// Translates an ISA IRQ to a GSI using the MADT overrides, then programs
// the matching IOAPIC redirection entry to deliver the vector to destApicId.
bool IOAPIC_RouteISA(uint8_t isaIrq, uint8_t vector, uint32_t destApicId) {
    uint32_t gsi = isaIrq;
    uint16_t flags = 0;
    for (int i = 0; i < g_overrideCount; i++) {
        if (g_overrides[i].source == isaIrq) {
            gsi   = g_overrides[i].gsi;
            flags = g_overrides[i].flags;
            break;
        }
    }

    for (int i = 0; i < g_ioapicCount; i++) {
        IoApic* io = &g_ioapics[i];
        if (gsi < io->gsiBase || gsi >= io->gsiBase + io->entries) continue;

        uint32_t index = gsi - io->gsiBase;
        uint32_t low = vector;
        if ((flags & 3) == 3)        low |= REDIR_ACTIVE_LOW;
        if (((flags >> 2) & 3) == 3) low |= REDIR_LEVEL;

        Write(io, IOAPIC_REDIR(index) + 1, destApicId << 24);
        Write(io, IOAPIC_REDIR(index),     low);
        return true;
    }
    return false;
}

static IoApic* FindIo(uint32_t gsi, uint32_t* index) {
    for (int i = 0; i < g_ioapicCount; i++) {
        IoApic* io = &g_ioapics[i];
        if (gsi >= io->gsiBase && gsi < io->gsiBase + io->entries) { *index = gsi - io->gsiBase; return io; }
    }
    return NULL;
}

// Programs one GSI (no ISA override lookup). The entry is live as soon as this returns.
bool IOAPIC_RouteGsi(uint32_t gsi, uint8_t vector, uint32_t destApicId, bool activeLow, bool level) {
    uint32_t index;
    IoApic* io = FindIo(gsi, &index);
    if (!io) return false;
    uint32_t low = vector;
    if (activeLow) low |= REDIR_ACTIVE_LOW;
    if (level)     low |= REDIR_LEVEL;
    // quiet while the destination changes
    Write(io, IOAPIC_REDIR(index), low | REDIR_MASKED);
    Write(io, IOAPIC_REDIR(index) + 1, destApicId << 24);
    Write(io, IOAPIC_REDIR(index), low);
    return true;
}

void IOAPIC_SetMask(uint32_t gsi, bool masked) {
    uint32_t index;
    IoApic* io = FindIo(gsi, &index);
    if (!io) return;
    uint32_t low = Read(io, IOAPIC_REDIR(index));
    low = masked ? (low | REDIR_MASKED) : (low & ~REDIR_MASKED);
    Write(io, IOAPIC_REDIR(index), low);
}
