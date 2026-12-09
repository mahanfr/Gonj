#ifndef USB_KEYBOARD_HEADER
#define USB_KEYBOARD_HEADER

#include "xhci.h"

void USB_KeyboardReport(const uint8_t report[8]);
void USB_KeyboardTick(void);
void USB_KeyboardReset(void);

bool USB_KeyboardSetup(XHCI* x, XHCIDevice* d);
bool USB_KeyboardStart(XHCI* x, XHCIDevice* d);
void USB_KeyboardEvent(XHCI* x, XHCIDevice* d, uint32_t code);
void USB_KeyboardRingRewind(XHCIDevice* d);
bool USB_KeyboardRecover(XHCI* x, XHCIDevice* d);

#endif // !USB_KEYBOARD_HEADER
