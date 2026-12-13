#include "ahci.h"
#include "../pci/pci.h"
#include <stdbool.h>
#include <stdint.h>
#include "../paging/page_frame_allocator.h"
#include "../memory/heap.h"
#include "../memory.h"
#include "../memory/vmm.h"
#include "../block/block.h"
#include "../stb_sprintf.h"
#include "fis.h"

#define MAX_AHCI_PORTS 32
#define HBA_PORT_DEV_PRESENT 0x3
#define HBA_PORT_IPM_ACTIVE 0x1
#define HBA_PxCMD_CR 0x8000
#define HBA_PxCMD_FRE 0x0010
#define HBA_PxCMD_ST 0x0001
#define HBA_PxCMD_FR 0x4000
#define HBA_PxIS_TFES (1u << 30)   // task file error
#define HBA_PxIS_HBFS (1u << 29)   // host bus fatal
#define HBA_PxIS_HBDS (1u << 28)   // host bus data error
#define HBA_PxIS_IFS  (1u << 27)   // interface fatal
#define HBA_PxIS_FATAL (HBA_PxIS_TFES | HBA_PxIS_HBFS | HBA_PxIS_HBDS | HBA_PxIS_IFS)
#define ATA_DEV_ERR 0x01
#define ATA_DEV_DF  0x20

#define SATA_SIG_ATAPI 0xEB140101
#define SATA_SIG_ATA   0x00000101
#define SATA_SIG_SEMB  0xC33C0101
#define SATA_SIG_PM    0x96690101

#define AHCI_PRDT_ENTRIES   8
#define AHCI_BOUNCE_PAGES   16
#define AHCI_BOUNCE_SECTORS ((AHCI_BOUNCE_PAGES * MEM_FRAME_SIZE) / 512)
#define AHCI_CMD_TABLE_SIZE (sizeof(HBACommandTable) + AHCI_PRDT_ENTRIES * sizeof(HBAPRDTEntry)) // 256

_Static_assert(sizeof(HBACommandTable)    == 128,   "cmd table header must be 128 bytes");
_Static_assert(sizeof(HBAPRDTEntry)       == 16,    "PRDT entry must be 16 bytes");
_Static_assert(sizeof(HBACommandHeader)   == 32,    "cmd header must be 32 bytes");
_Static_assert(sizeof(FIS_REG_H2D)        == 20,    "H2D FIS must be 20 bytes");
_Static_assert(sizeof(HBAPort)            == 0x80,  "port regs must be 0x80 bytes");
_Static_assert(offsetof(HBAMemory, ports) == 0x100, "ports start at 0x100");

static uint32_t g_sataCount;


// Reads a port's SATA status and signature to classify the attached
// device.
static enum AHCI_PortType CheckPortType(volatile HBAPort* port) {
    uint32_t sataStatus = port->sataStatus;

    uint8_t interfacePowerManagment = (sataStatus >> 8) & 0xF;
    uint8_t deviceDetection = sataStatus & 0xF;

    if (deviceDetection != HBA_PORT_DEV_PRESENT) return AHCI_PT_None;
    if (interfacePowerManagment != HBA_PORT_IPM_ACTIVE) return AHCI_PT_None;

    switch (port->signature) {
        case SATA_SIG_ATAPI:
            return AHCI_PT_SATAPI;
        case SATA_SIG_ATA:
            return AHCI_PT_SATA;
        case SATA_SIG_PM:
            return AHCI_PT_PM;
        case SATA_SIG_SEMB:
            return AHCI_PT_SEMB;
        default:
            return AHCI_PT_None;
    }
}

// Clears the port error and interrupt status registers, then restarts
// the command engine.
static bool AHCI_RecoverPort(AHCI_Port* self) {
    self->hbaPort->sataError = 0xFFFFFFFF;
    self->hbaPort->interruptStatus = 0xFFFFFFFF;
    if (!AHCI_Port_StopCMD(self)) return false;
    return AHCI_Port_StartCMD(self);
}

// Reads through the port's identity-mapped bounce buffer, so buf can be heap memory.
static bool AHCI_BlockRead(BlockDev* dev, uint64_t lba, uint32_t count, void* buf) {
    AHCI_Port* port = (AHCI_Port*) dev->ctx;
    uint8_t* out = (uint8_t*) buf;
    while (count > 0) {
        uint32_t n = count < AHCI_BOUNCE_SECTORS ? count : AHCI_BOUNCE_SECTORS;
        if (!AHCI_Port_Read(port, lba, n, port->buffer) &&
            !AHCI_Port_Read(port, lba, n, port->buffer)) return false;   // one retry
        MEM_Copy(out, port->buffer, (uint64_t) n * 512);
        out += (uint64_t) n * 512; lba += n; count -= n;
    }
    return true;
}

// Allocates the driver, enables bus mastering, maps the ABAR, probes the
// ports and reads each disk's first sector to detect a FAT16 filesystem.
AHCIDriver* AHCI_AHCIDriver(PCIDeviceHeader *pci) {
    AHCIDriver* drv = MEM_Malloc(sizeof(AHCIDriver));
    if (!drv) return NULL;
    MEM_Set(drv, 0, sizeof(AHCIDriver));
    drv->pciBaseAddress = pci;

    volatile uint16_t* cmd = &pci->command;
    *cmd |= (1u << 1) | (1u << 2);

    uint64_t abarPhys = (uint64_t) ((PCIHeader0*) pci)->BAR5 & ~0xFULL;
    if (abarPhys == 0) { MEM_Free(drv); return NULL; }
    HBAMemory* abar = (HBAMemory*) VMM_MapMMIO(abarPhys, 0x2000);
    if (abar == NULL)  { MEM_Free(drv); return NULL; }

    drv->abar = abar;
    drv->abar->globalHostControl |= (1u << 31);

    uint32_t cap = drv->abar->hostCapability;
    drv->slots = ((cap >> 8) & 0x1F) + 1;
    drv->s64 = (cap >> 31) & 1;

    AHCI_AHCIDriver_ProbePorts(drv);
    for (int i=0; i < drv->portCount; i++) {
        AHCI_Port* port = drv->ports[i];
        if (!AHCI_Port_Configure(port, drv->slots, drv->s64)) continue;

        port->buffer = (uint8_t*) PFA_RequestContiguous(AHCI_BOUNCE_PAGES, drv->s64 ? 0 : 0x100000000ULL);
        if (!port->buffer) continue;
        MEM_Set(port->buffer, 0, AHCI_BOUNCE_PAGES * MEM_FRAME_SIZE);

        char name[BLOCK_NAME_MAX];
        stbsp_snprintf(name, sizeof(name), "sata%u", g_sataCount++);
        BlockDev* disk = Block_Add(name, 512, 0, AHCI_BlockRead, port);
        if (disk) Block_ScanPartitions(disk);
    }

    return drv;
}

// Stores every implemented port whose device is an active SATA drive.
void AHCI_AHCIDriver_ProbePorts(AHCIDriver* self) {
    uint32_t impelmented = self->abar->portsImplemented;
    for(uint32_t i=0; i< MAX_AHCI_PORTS; i++) {
        if (!(impelmented & (1u << i))) continue;
        if (CheckPortType(&self->abar->ports[i]) != AHCI_PT_SATA) continue;

        AHCI_Port* port = MEM_Malloc(sizeof(AHCI_Port));
        if (!port) break;
        MEM_Set(port, 0, sizeof(AHCI_Port));
        port->portType   = AHCI_PT_SATA;
        port->hbaPort    = (HBAPort*) &self->abar->ports[i];
        port->portNumber = (uint8_t) i;
        self->ports[self->portCount++] = port;
    }
}

// Builds a single-PRDT DMA read command, waits for the port to be idle,
// issues it and recovers the port on error or timeout.
bool AHCI_Port_Read(AHCI_Port *self, uint64_t sector, uint32_t sectorCount, void *buffer) {
    uint32_t sectorL = (uint32_t) sector;
    uint32_t sectorH = (uint32_t) (sector >> 32);

    self->hbaPort->interruptStatus = (uint32_t) -1;

    HBACommandHeader* cmdHeader = &self->cmdList[0];
    cmdHeader->commandFISLength = sizeof(FIS_REG_H2D) / sizeof(uint32_t);
    cmdHeader->write = 0;
    cmdHeader->prdtLength = 1;

    HBACommandTable* cmdTable = self->cmdTables[0];
    MEM_Set(cmdTable, 0, AHCI_CMD_TABLE_SIZE);

    cmdTable->prdtEntry[0].dataBaseAddress = (uint32_t) (uint64_t) buffer;
    cmdTable->prdtEntry[0].dataBaseAddressUpper = (uint32_t) ((uint64_t)buffer >> 32);
    cmdTable->prdtEntry[0].byteCount = (sectorCount << 9) - 1;
    cmdTable->prdtEntry[0].interruptOnCompletion = 1;

    FIS_REG_H2D* cmdFIS = (FIS_REG_H2D*) (&cmdTable->commandFIS);

    cmdFIS->fisType = FIS_TYPE_REG_H2D;
    cmdFIS->commandControl = 1;
    cmdFIS->command = ATA_CMD_READ_DMA_EX;

    cmdFIS->lba0 = (uint8_t) sectorL;
    cmdFIS->lba1 = (uint8_t) (sectorL >> 8);
    cmdFIS->lba2 = (uint8_t) (sectorL >> 16);
    cmdFIS->lba3 = (uint8_t) sectorH;
    cmdFIS->lba4 = (uint8_t) (sectorH >> 8);
    cmdFIS->lba5 = (uint8_t) (sectorH >> 16);

    cmdFIS->deviceRegister = 1 << 6;

    cmdFIS->countLow = sectorCount & 0xFF;
    cmdFIS->countHigh = (sectorCount >> 8) & 0xFF;

    uint64_t spin = 0;

    while((self->hbaPort->taskFileData & (ATA_DEV_BUSY | ATA_DEV_DRQ))
            && spin < 1000000) spin++;
    if (spin == 1000000) return false;

    volatile HBAPort* p = self->hbaPort;
    const uint32_t slotMask = 1u << 0;
    p->commandIssue = slotMask;

    uint32_t timeout = 10000000;
    while (p->commandIssue & slotMask) {
        if (p->interruptStatus & HBA_PxIS_FATAL) {
            AHCI_RecoverPort(self);
            return false;
        }
        if (--timeout == 0) {
            AHCI_RecoverPort(self);
            return false;
        }
    }

    // The slot cleared; was it success?
    if ((p->interruptStatus & HBA_PxIS_FATAL) ||
        (p->taskFileData & (ATA_DEV_ERR | ATA_DEV_DF))) {
        AHCI_RecoverPort(self);
        return false;
    }
    return true;
}

// Stops the command engine, allocates the command list, FIS and command
// tables, programs their addresses, then restarts the engine.
bool AHCI_Port_Configure(AHCI_Port *self, uint32_t slots, bool s64) {
    (void) slots;
    if (!AHCI_Port_StopCMD(self)) return false;

    uint64_t limit = s64 ? 0 : 0x100000000ULL;
    uint8_t* cmdList = PFA_RequestContiguous(1, limit);
    uint8_t* fis     = PFA_RequestContiguous(1, limit);
    uint8_t* tables  = PFA_RequestContiguous(2, limit);

    if (!cmdList || !fis || !tables) {
        if (cmdList) PFA_FreePage(cmdList);
        if (fis)     PFA_FreePage(fis);
        if (tables)  PFA_FreePages(tables, 2);
        return false;
    }

    MEM_Set(cmdList, 0, MEM_FRAME_SIZE);
    MEM_Set(fis,     0, MEM_FRAME_SIZE);
    MEM_Set(tables,  0, MEM_FRAME_SIZE * 2);

    self->cmdList = (HBACommandHeader*) cmdList;
    self->fis     = fis;

    self->hbaPort->commandListBase      = (uint32_t)(uint64_t) self->cmdList;
    self->hbaPort->commandListBaseUpper = (uint32_t)((uint64_t) self->cmdList >> 32);
    self->hbaPort->fisBaseAddress       = (uint32_t)(uint64_t) self->fis;
    self->hbaPort->fisBaseAddressUpper  = (uint32_t)((uint64_t) self->fis >> 32);

    for (int i = 0; i < 32; i++) {
        uint8_t* table = tables + (uint64_t) i * AHCI_CMD_TABLE_SIZE;
        self->cmdTables[i] = (HBACommandTable*) table;

        self->cmdList[i].prdtLength = AHCI_PRDT_ENTRIES;
        self->cmdList[i].commandTableBaseAddress      = (uint32_t)(uint64_t) table;
        self->cmdList[i].commandTableBaseAddressUpper = (uint32_t)((uint64_t) table >> 32);
    }

    return AHCI_Port_StartCMD(self);
}

// Spins up to the given number of iterations waiting for the masked bits
// of a register to become zero.
static bool WaitBitsClear(volatile uint32_t* reg, uint32_t mask, uint32_t spins) {
    while (spins--) {
        if ((*reg & mask) == 0) return true;
    }
    return false;
}

// Clears the ST and FRE bits and waits for the command engine to stop.
bool AHCI_Port_StopCMD(AHCI_Port *self) {
    volatile HBAPort* p = self->hbaPort;

    p->cmdSts &= ~HBA_PxCMD_ST;
    if (!WaitBitsClear(&p->cmdSts, HBA_PxCMD_CR, 5000000)) return false;

    p->cmdSts &= ~HBA_PxCMD_FRE;
    if (!WaitBitsClear(&p->cmdSts, HBA_PxCMD_FR, 5000000)) return false;

    return true;
}

// Waits for the command engine to be idle, then enables FIS reception
// and starts command processing.
bool AHCI_Port_StartCMD(AHCI_Port *self) {
    volatile HBAPort* p = self->hbaPort;

    if (!WaitBitsClear(&p->cmdSts, HBA_PxCMD_CR, 5000000)) return false;

    p->cmdSts |= HBA_PxCMD_FRE;
    p->cmdSts |= HBA_PxCMD_ST;
    return true;
}
