#ifndef USB_KEYBOARD_HEADER
#define USB_KEYBOARD_HEADER

#include "xhci.h"

void USB_Keyboard_Report(const uint8_t report[8]);
void USB_Keyboard_Tick(void);

bool USB_SetupKeyboard(XHCI* x, XHCIDevice* d);
bool USB_StartKeyboard(XHCI* x, XHCIDevice* d);
void USB_KeyboardEvent(XHCI* x, XHCIDevice* d, uint32_t code);

#endif // !USB_KEYBOARD_HEADER
