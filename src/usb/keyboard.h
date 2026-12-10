#ifndef USB_KEYBOARD_HEADER
#define USB_KEYBOARD_HEADER

#include "xhci.h"

void KeyboardTick(void);
void KeyboardReset(void);

bool KeyboardSetup(XHCI* x, XHCIDevice* d);
bool KeyboardStart(XHCI* x, XHCIDevice* d);
void KeyboardEvent(XHCI* x, XHCIDevice* d, uint32_t code);
bool KeyboardRecover(XHCI* x, XHCIDevice* d);

#endif // !USB_KEYBOARD_HEADER
