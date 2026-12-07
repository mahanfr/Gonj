#ifndef USB_XCHI_HEADER
#define USB_XCHI_HEADER

#include <stdbool.h>
#include "../pci/pci.h"

bool XHCI_Init(PCIDeviceHeader* pci);

#endif // !USB_XCHI_HEADER
