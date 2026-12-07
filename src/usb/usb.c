#include "usb.h"

// Walks a configuration descriptor blob (config + interfaces + endpoints +
// class descriptors) and returns the first HID boot keyboard interface
// (alternate setting 0) together with its interrupt IN endpoint.
bool USB_FindBootKeyboard(const uint8_t* cfg, uint32_t len, USBBootKeyboard* out) {
    if (len < sizeof(USBConfigDescriptor)) return false;
    const USBConfigDescriptor* c = (const USBConfigDescriptor*) cfg;
    if (c->bDescriptorType != USB_DESC_CONFIG || c->bLength < sizeof(USBConfigDescriptor)) return false;

    uint32_t total = c->wTotalLength < len ? c->wTotalLength : len;
    bool inKeyboard = false;

    uint32_t off = c->bLength;
    while (off + 2 <= total) {
        uint8_t dlen  = cfg[off];
        uint8_t dtype = cfg[off + 1];
        if (dlen < 2 || off + dlen > total) break;

        if (dtype == USB_DESC_INTERFACE && dlen >= sizeof(USBInterfaceDescriptor)) {
            const USBInterfaceDescriptor* i = (const USBInterfaceDescriptor*)(cfg + off);
            inKeyboard = i->bAlternateSetting == 0
                      && i->bInterfaceClass    == USB_CLASS_HID
                      && i->bInterfaceSubClass == HID_SUBCLASS_BOOT
                      && i->bInterfaceProtocol == HID_PROTOCOL_KEYBOARD;
            if (inKeyboard) {
                out->configValue     = c->bConfigurationValue;
                out->interfaceNumber = i->bInterfaceNumber;
            }
        } else if (dtype == USB_DESC_ENDPOINT && dlen >= sizeof(USBEndpointDescriptor) && inKeyboard) {
            const USBEndpointDescriptor* e = (const USBEndpointDescriptor*)(cfg + off);
            if ((e->bmAttributes & 3) == 3 && (e->bEndpointAddress & 0x80)) {
                out->epAddress   = e->bEndpointAddress;
                out->epMaxPacket = e->wMaxPacketSize & 0x7FF;
                out->epInterval  = e->bInterval;
                return true;
            }
        }
        off += dlen;
    }
    return false;
}
