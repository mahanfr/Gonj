#ifndef USB_HUB_HEADER
#define USB_HUB_HEADER

#include "xhci.h"

bool HubSetup(XHCI* x, XHCIDevice* d);
void HubEvent(XHCI* x, XHCIDevice* d, uint32_t code);
void ServiceHubs(XHCI* x);

#endif // !USB_HUB_HEADER
