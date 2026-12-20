#include "pci.h"
#include "acpi.h"
#include "../ahci/ahci.h"
#include "../paging/page_table_manager.h"
#include "../graphics/terminal.h"
#include "../usb/xhci.h"
#include <stdint.h>

// Maps one PCI function, skips empty slots and hands AHCI-class devices
// (mass storage, SATA, AHCI) to the AHCI driver.
static void EnumerateFunction(uint64_t deviceAddress, uint64_t func) {
    uint64_t offset = func << 12;

    uint64_t functionAddr = deviceAddress + offset;
    PTM_MapMemoryEx((void*) functionAddr, (void*) functionAddr, true);
    PCIDeviceHeader* pciDeviceHeader = (PCIDeviceHeader*) functionAddr;

    if (pciDeviceHeader->vendorID == 0xFFFF) return;

    print("venderID: %X, DeviceID: %d\n", pciDeviceHeader->vendorID, pciDeviceHeader->deviceID);

    if (pciDeviceHeader->Class == 0x01 &&
            pciDeviceHeader->subclass == 0x06 &&
            pciDeviceHeader->progIF == 0x01) {
#ifdef KERNEL_AHCI
        (void) AHCI_AHCIDriver(pciDeviceHeader);
#endif
    } else if (pciDeviceHeader->Class == 0x0C && pciDeviceHeader->subclass == 0x03 &&
            pciDeviceHeader->progIF == 0x30) {
        (void) USB_Init(pciDeviceHeader);
    }
}

// Maps one PCI device and enumerates its functions when it is
// multifunction or single function.
static void EnumerateDevice(uint64_t busAddress, uint64_t device) {
    uint64_t deviceAddr = busAddress + (device << 15);
    PTM_MapMemoryEx((void*) deviceAddr, (void*) deviceAddr, true);
    PCIDeviceHeader* h = (PCIDeviceHeader*) deviceAddr;

    if (h->vendorID == 0xFFFF) return;

    uint64_t nfuncs = (h->headerType & 0x80) ? 8 : 1;
    for(uint64_t func = 0; func < nfuncs; func++) {
        EnumerateFunction(deviceAddr, func);
    }
}

// Maps one PCI bus and enumerates all 32 possible devices on it.
static void EnumerateBus(uint64_t baseAddress, uint64_t bus) {
    uint64_t offset = bus << 20;

    uint64_t busAddr = baseAddress + offset;
    PTM_MapMemoryEx((void*) busAddr, (void*) busAddr, true);

    PCIDeviceHeader* pciDeviceHeader = (PCIDeviceHeader*) busAddr;

    if (pciDeviceHeader->vendorID == 0xFFFF) return;

    for(uint64_t dev = 0; dev < 32; dev++) {
        EnumerateDevice(busAddr, dev);
    }
}

// Walks every MCFG entry and enumerates the buses each one describes.
void PCI_EnumeratePCI(MCFGHeader* mcfg) {
    if (!mcfg) return;
    int enteries = ((mcfg->header.lenght) - sizeof(MCFGHeader)) / sizeof(DeviceConfig);
    for (int i = 0; i < enteries; i++) {
        DeviceConfig* dev_config = (DeviceConfig*)(
                (uint64_t)mcfg +
                sizeof(MCFGHeader) +
                (sizeof(DeviceConfig) * i)
            );
        for(uint64_t bus = dev_config->startBus; bus <= dev_config->endBus; bus++) {
            EnumerateBus(dev_config->baseAddress, bus);
        }
    }
}

// returns the BAR's physical base and stores its size
uint64_t PCI_ReadBar(PCIDeviceHeader* dev, int index, uint64_t* sizeOut) {
    volatile uint32_t* bars = (volatile uint32_t*) &((PCIHeader0*) dev)->BAR0;
    volatile uint16_t* cmd  = &dev->command;

    uint32_t lo = bars[index];
    if (lo & 1) { *sizeOut = 0; return 0; }
    bool is64 = ((lo >> 1) & 3) == 2;
    uint32_t hi = is64 ? bars[index + 1] : 0;
    uint64_t base = (lo & ~0xFULL) | ((uint64_t) hi << 32);

    uint16_t saved = *cmd;
    *cmd = saved & ~7u;

    bars[index] = 0xFFFFFFFF;
    uint64_t mask = bars[index] & ~0xFULL;
    bars[index] = lo;
    if (is64) {
        bars[index + 1] = 0xFFFFFFFF;
        mask |= (uint64_t) bars[index + 1] << 32;
        bars[index + 1] = hi;
    } else {
        mask |= 0xFFFFFFFF00000000ULL;
    }

    *cmd = saved;
    *sizeOut = ~mask + 1;
    return base;
}
