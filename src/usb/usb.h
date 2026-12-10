#ifndef USB_HEADER
#define USB_HEADER

#include <stdint.h>
#include <stdbool.h>

#define USB_DESC_DEVICE           0x01
#define USB_DESC_CONFIG           0x02
#define USB_DESC_INTERFACE        0x04
#define USB_DESC_ENDPOINT         0x05
#define USB_DESC_HUB              0x29

#define USB_REQ_GET_STATUS        0x00
#define USB_REQ_CLEAR_FEATURE     0x01
#define USB_REQ_SET_FEATURE       0x03
#define USB_REQ_GET_DESCRIPTOR    0x06
#define USB_REQ_SET_CONFIGURATION 0x09

#define USB_CLASS_HID             0x03
#define USB_CLASS_HUB             0x09
#define USB_ANY                   0xFF

#define HID_SUBCLASS_BOOT         0x01
#define HID_PROTOCOL_KEYBOARD     0x01
#define HID_REQ_SET_IDLE          0x0A
#define HID_REQ_SET_PROTOCOL      0x0B

#define HUB_PC_CONNECTION         0x01
#define HUB_PC_RESET              0x10
#define HUB_FEAT_PORT_RESET       0x04
#define HUB_FEAT_PORT_POWER       0x08
#define HUB_PS_CONNECTION         0x01
#define HUB_PS_ENABLE             0x02
#define HUB_PS_LOW_SPEED          0x200
#define HUB_PS_HIGH_SPEED         0x400
#define HUB_FEAT_C_PORT_BASE      16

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
    uint16_t wTotalLength;
    uint8_t  bNumInterfaces;
    uint8_t  bConfigurationValue;
    uint8_t  iConfiguration;
    uint8_t  bmAttributes;
    uint8_t  bMaxPower;
} __attribute__((packed)) USBConfigDescriptor;

typedef struct {
    uint8_t bLength;
    uint8_t bDescriptorType;
    uint8_t bInterfaceNumber;
    uint8_t bAlternateSetting;
    uint8_t bNumEndpoints;
    uint8_t bInterfaceClass;
    uint8_t bInterfaceSubClass;
    uint8_t bInterfaceProtocol;
    uint8_t iInterface;
} __attribute__((packed)) USBInterfaceDescriptor;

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

typedef struct {
    uint8_t  bLength;
    uint8_t  bDescriptorType;
    uint8_t  bEndpointAddress;
    uint8_t  bmAttributes;
    uint16_t wMaxPacketSize;
    uint8_t  bInterval;
} __attribute__((packed)) USBEndpointDescriptor;

_Static_assert(sizeof(USBSetupPacket)         == 8,  "setup packet must be 8 bytes");
_Static_assert(sizeof(USBDeviceDescriptor)    == 18, "device descriptor must be 18 bytes");
_Static_assert(sizeof(USBConfigDescriptor)    == 9,  "config descriptor must be 9 bytes");
_Static_assert(sizeof(USBInterfaceDescriptor) == 9,  "interface descriptor must be 9 bytes");
_Static_assert(sizeof(USBEndpointDescriptor)  == 7,  "endpoint descriptor must be 7 bytes");

/* First interrupt IN endpoint of the first interface matching class/subclass/protocol. */
typedef struct {
    uint8_t  configValue;
    uint8_t  interfaceNumber;
    uint8_t  epAddress;
    uint16_t epMaxPacket;
    uint8_t  epInterval;
} USBIntrEp;

bool FindIntrEp(const uint8_t* cfg, uint32_t len, uint8_t cls, uint8_t sub, uint8_t proto, USBIntrEp* out);

#endif // !USB_HEADER
