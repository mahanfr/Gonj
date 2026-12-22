#include "bundle.h"
#include "../memory.h"
#include "../utils/bytes.h"
#include "../utils/str.h"

#define BUNDLE_MAX   64
#define ENTRY_BYTES  48

static BundleEntry g_entries[BUNDLE_MAX];
static uint32_t    g_count;

bool Bundle_Init(const void* base, uint64_t size) {
    g_count = 0;
    const uint8_t* b = (const uint8_t*) base;
    if (!b || size < 16 || memcmp(b, "GONJBNDL", 8) != 0) return false;

    uint32_t version = Le32(b + 8);
    uint32_t count   = Le32(b + 12);
    if (version != 1 || count > BUNDLE_MAX) return false;

    uint64_t tableEnd = 16 + (uint64_t) count * ENTRY_BYTES;
    if (tableEnd > size) return false;

    for (uint32_t i = 0; i < count; i++) {
        const uint8_t* e = b + 16 + (uint64_t) i * ENTRY_BYTES;
        uint64_t offset = Le64(e + 32), len = Le64(e + 40);

        bool terminated = false;
        for (int k = 0; k < 32; k++) if (e[k] == 0) { terminated = true; break; }
        if (!terminated || e[0] == 0) return false;
        if (offset < tableEnd || offset > size || len > size - offset) return false;

        Str_Copy(g_entries[i].name, (const char*) e, sizeof(g_entries[i].name));
        g_entries[i].data = b + offset;
        g_entries[i].size = len;
    }
    g_count = count;
    return true;
}

uint32_t Bundle_Count(void) { return g_count; }

const BundleEntry* Bundle_At(uint32_t index) { return index < g_count ? &g_entries[index] : NULL; }

const BundleEntry* Bundle_Find(const char* name) {
    for (uint32_t i = 0; i < g_count; i++)
        if (Str_Cmp(g_entries[i].name, name) == 0) return &g_entries[i];
    return NULL;
}
