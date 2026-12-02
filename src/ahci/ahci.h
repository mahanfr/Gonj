#ifndef AHCI_HEADER
#define AHCI_HEADER

#include "../pci/pci.h"
#include "fis.h"
#include <stdint.h>
#include <stdbool.h>

enum AHCI_PortType {
    AHCI_PT_None = 0,
    AHCI_PT_SATA = 1,
    AHCI_PT_SEMB = 2,
    AHCI_PT_PM = 3,
    AHCI_PT_SATAPI = 4,
};

typedef struct {
    volatile uint32_t commandListBase;
    volatile uint32_t commandListBaseUpper;
    volatile uint32_t fisBaseAddress;
    volatile uint32_t fisBaseAddressUpper;
    volatile uint32_t interruptStatus;
    volatile uint32_t interruptEnable;
    volatile uint32_t cmdSts;
    volatile uint32_t rsv0;
    volatile uint32_t taskFileData;
    volatile uint32_t signature;
    volatile uint32_t sataStatus;
    volatile uint32_t sataControl;
    volatile uint32_t sataError;
    volatile uint32_t sataActive;
    volatile uint32_t commandIssue;
    volatile uint32_t sataNotification;
    volatile uint32_t fisSwitchControl;
    volatile uint32_t rsv1[11];
    volatile uint32_t vendor[4];
} HBAPort;

typedef struct  {
    volatile uint32_t hostCapability;
    volatile uint32_t globalHostControl;
    volatile uint32_t interruptStatus;
    volatile uint32_t portsImplemented;
    volatile uint32_t version;
    volatile uint32_t cccControl;
    volatile uint32_t cccPorts;
    volatile uint32_t enclosureManagementLocation;
    volatile uint32_t enclosureManagementControl;
    volatile uint32_t hostCapabilitiesExtended;
    volatile uint32_t biosHandoffCtrlSts;
    volatile uint8_t rsv0[0x74];
    volatile uint8_t vendor[0x60];
    volatile HBAPort ports[1];
} HBAMemory;

typedef struct {
    uint8_t commandFISLength:5;
    uint8_t atapi:1;
    uint8_t write:1;
    uint8_t prefetchable:1;

    uint8_t reset:1;
    uint8_t bist:1;
    uint8_t clearBusy:1;
    uint8_t rsv0:1;
    uint8_t portMultiplier:4;

    uint16_t prdtLength;
    uint32_t prdbCount;
    uint32_t commandTableBaseAddress;
    uint32_t commandTableBaseAddressUpper;
    uint32_t rsv1[4];
} HBACommandHeader;

typedef struct {
    HBAPort*           hbaPort;
    enum AHCI_PortType portType;
    uint8_t*           buffer;
    uint8_t            portNumber;    // HBA port index (0..31)
    HBACommandHeader*  cmdList;       // 32 headers (1KB)
    void*              fis;           // received-FIS area (256B)
    HBACommandTable*   cmdTables[32]; // one per slot
} AHCI_Port;

bool AHCI_Port_Configure(AHCI_Port *self, uint32_t slots, bool s64);
bool AHCI_Port_StartCMD(AHCI_Port* self);
bool AHCI_Port_StopCMD(AHCI_Port* self);
bool AHCI_Port_Read(AHCI_Port* self, uint64_t sector, uint32_t sectorCount, void* buffer);

typedef struct {
    PCIDeviceHeader* pciBaseAddress;
    HBAMemory* abar;
    AHCI_Port* ports[32];
    uint8_t portCount;
    uint32_t slots;
    bool s64;
} AHCIDriver;

AHCIDriver* AHCI_AHCIDriver(PCIDeviceHeader* pciBaseAddress);
void AHCI_AHCIDriver_ProbePorts(AHCIDriver* self);

#endif
