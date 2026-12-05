#include "acpi.h"
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
#include "../memory.h"

#define ACPI_MAX_TABLE_LEN (16u * 1024u * 1024u)

// Returns true when all bytes of a table sum to zero, the ACPI checksum
// condition.
static bool SumIsZero(const void* data, size_t len) {
    const uint8_t* p = (const uint8_t*) data;
    uint8_t sum = 0;
    for (size_t i=0; i < len; i++) sum = (uint8_t) (sum + p[i]);
    return sum == 0;
}

// Compares n bytes of a table signature with the expected string.
static bool SigEq(const unsigned char* sig, const char* expected, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (sig[i] != (unsigned char) expected[i]) return false;
    }
    return true;
}

// Checks the RSDP signature and checksums, validating the extended part
// when the revision is 2 or later.
bool ACPI_ValidateRSDP(const RSDP2* rsdp) {
    if (rsdp == NULL) return false;
    if (!SigEq(rsdp->signature, "RSD PTR ", 8)) return false;
    if (!SumIsZero(rsdp, 20)) return false;
    if (rsdp->revision >= 2) {
        if (rsdp->length < sizeof(RSDP2))   return false;
        if (!SumIsZero(rsdp, rsdp->length)) return false;
    }
    return true;
}

// Validates an ACPI table header at address: length bounds, signature and
// checksum, returning NULL when any check fails.
static const SDTHeader* ValidateSDT(uint64_t address, const char* signature) {
    if (address == 0) return NULL;
    const SDTHeader* h = (const SDTHeader*) address;

    if (h->lenght < sizeof(SDTHeader) || h->lenght > ACPI_MAX_TABLE_LEN) return NULL;
    if (signature != NULL && !SigEq(h->signature, signature, 4)) return NULL;
    if (!SumIsZero(h, h->lenght)) return NULL;
    return h;
}

// Finds an ACPI table by signature by searching the XSDT (or the RSDT on
// ACPI 1.0 systems) and validating each candidate.
void* ACPI_FindTable(const RSDP2* rsdp, const char* signature) {
    if (!ACPI_ValidateRSDP(rsdp)) return NULL;

    const SDTHeader* root = NULL;
    size_t entrySize = 8;
    if (rsdp->revision >= 2)
        root = ValidateSDT(rsdp->XSDTAddress, "XSDT");

    if (root == NULL) {
        root = ValidateSDT(rsdp->RSDTAddress, "RSDT");
        entrySize = 4;
    }
    if (root == NULL) return NULL;

    size_t count = (root->lenght - sizeof(SDTHeader)) / entrySize;
    const uint8_t* entries = (const uint8_t*) root + sizeof(SDTHeader);
    for (size_t i = 0; i < count; i++) {
        uint64_t address = 0;
        memcpy(&address, entries + i * entrySize, entrySize);
        if (address == 0) continue;

        const SDTHeader* h = (const SDTHeader*) address;
        if (!SigEq(h->signature, signature, 4)) continue;
        if (h->lenght < sizeof(SDTHeader) || h->lenght > ACPI_MAX_TABLE_LEN) continue;
        if (!SumIsZero(h, h->lenght)) continue;
        return (void*) h;
    }
    return NULL;
}
