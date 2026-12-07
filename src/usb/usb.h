#ifndef USB_HEADER
#define USB_HEADER

#include <stdint.h>

#define USB_REQ_GET_DESCRIPTOR  6
#define USB_DESC_DEVICE         1
#define USB_DESC_CONFIG         2

typedef struct {
    uint8_t  bmRequestType;
    uint8_t  bRequest;
    uint16_t wValue;
    uint16_t wIndex;
    uint16_t wLength;
} __attribute__((packed)) USBSetupPacket;

typedef struct {
    uint8_t  bLength;
    uint8_t  bDescriptorType;
    uint16_t bcdUSB;
    uint8_t  bDeviceClass;
    uint8_t  bDeviceSubClass;
    uint8_t  bDeviceProtocol;
    uint8_t  bMaxPacketSize0;
    uint16_t idVendor;
    uint16_t idProduct;
    uint16_t bcdDevice;
    uint8_t  iManufacturer;
    uint8_t  iProduct;
    uint8_t  iSerialNumber;
    uint8_t  bNumConfigurations;
} __attribute__((packed)) USBDeviceDescriptor;

_Static_assert(sizeof(USBSetupPacket)      == 8,  "setup packet must be 8 bytes");
_Static_assert(sizeof(USBDeviceDescriptor) == 18, "device descriptor must be 18 bytes");

#endif // !USB_HEADER
