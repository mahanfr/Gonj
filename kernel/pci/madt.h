#ifndef PCI_MADT_HEADER
#define PCI_MADT_HEADER

#include "acpi.h"

#define MADT_TYPE_IOAPIC 1
#define MADT_TYPE_ISO    2

typedef struct {
    SDTHeader header;
    uint32_t  lapicAddress;
    uint32_t  flags;
} __attribute__((packed)) MADTHeader;

typedef struct {
    uint8_t type;
    uint8_t length;
} __attribute__((packed)) MADTEntryHeader;

typedef struct {
    MADTEntryHeader h;
    uint8_t  ioapicId;
    uint8_t  reserved;
    uint32_t address;
    uint32_t gsiBase;
} __attribute__((packed)) MADTIoApic;

typedef struct {
    MADTEntryHeader h;
    uint8_t  bus;
    uint8_t  source;
    uint32_t gsi;
    uint16_t flags;
} __attribute__((packed)) MADTIso;

#endif // !PCI_MADT_HEADER
