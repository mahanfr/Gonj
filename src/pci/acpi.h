#ifndef ACPI_HEADER
#define ACPI_HEADER

#include <stdbool.h>
#include <stdint.h>
#include "../common/rsdp.h"

typedef struct {
    unsigned char signature[4];
    uint32_t lenght;
    uint8_t  revision;
    uint8_t  checksum;
    uint8_t  OEMId[6];
    uint8_t  OEMTableId[8];
    uint32_t OEMRevision;
    uint32_t creatorId;
    uint32_t creatorRevision;
} __attribute__((packed)) SDTHeader;

typedef struct {
    SDTHeader header;
    uint64_t  reserved;
} __attribute__((packed)) MCFGHeader;

typedef struct {
    uint64_t baseAddress;
    uint16_t PCISegGroup;
    uint8_t  startBus;
    uint8_t  endBus;
    uint32_t reserved;
}__attribute__((packed)) DeviceConfig;

bool  ACPI_ValidateRSDP(const RSDP2* rsdp);
void* ACPI_FindTable   (const RSDP2* rsdp, const char* signature);

#endif
