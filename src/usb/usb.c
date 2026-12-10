#include "usb.h"

// Walks a configuration descriptor blob and returns the first interrupt IN
// endpoint of the first matching interface (alternate setting 0). USB_ANY
// matches any subclass or protocol.
bool FindIntrEp(const uint8_t* cfg, uint32_t len, uint8_t cls, uint8_t sub, uint8_t proto, USBIntrEp* out) {
    if (len < sizeof(USBConfigDescriptor)) return false;
    const USBConfigDescriptor* c = (const USBConfigDescriptor*) cfg;
    if (c->bDescriptorType != USB_DESC_CONFIG || c->bLength < sizeof(USBConfigDescriptor)) return false;

    uint32_t total = c->wTotalLength < len ? c->wTotalLength : len;
    bool match = false;

    uint32_t off = c->bLength;
    while (off + 2 <= total) {
        uint8_t dlen  = cfg[off];
        uint8_t dtype = cfg[off + 1];
        if (dlen < 2 || off + dlen > total) break;

        if (dtype == USB_DESC_INTERFACE && dlen >= sizeof(USBInterfaceDescriptor)) {
            const USBInterfaceDescriptor* i = (const USBInterfaceDescriptor*)(cfg + off);
            match = i->bAlternateSetting == 0
                 && i->bInterfaceClass    == cls
                 && (sub   == USB_ANY || i->bInterfaceSubClass == sub)
                 && (proto == USB_ANY || i->bInterfaceProtocol == proto);
            if (match) {
                out->configValue     = c->bConfigurationValue;
                out->interfaceNumber = i->bInterfaceNumber;
            }
        } else if (dtype == USB_DESC_ENDPOINT && dlen >= sizeof(USBEndpointDescriptor) && match) {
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
