#ifndef USB_KEYBOARD_HEADER
#define USB_KEYBOARD_HEADER

#include "xhci.h"

bool USB_SetupKeyboard(XHCI* x, XHCIDevice* d);
bool USB_StartKeyboard(XHCI* x, XHCIDevice* d);
void USB_KeyboardEvent(XHCI* x, XHCIDevice* d, uint32_t code);

#endif // !USB_KEYBOARD_HEADER
