#include "hub.h"
#include "xhci.h"
#include "usb.h"
#include "../graphics/basic_graphics.h"
#include "../memory.h"

// GET_STATUS on a hub port: 4 bytes, wPortStatus then wPortChange.
static bool HubGetPortStatus(XHCI* x, XHCIDevice* hub, uint32_t port,
                             uint16_t* status, uint16_t* change) {
    USBSetupPacket p = {
        .bmRequestType = 0xA3,
        .bRequest      = USB_REQ_GET_STATUS,
        .wValue        = 0,
        .wIndex        = (uint16_t) port,
        .wLength       = 4,
    };
    if (!XHCI_ControlTransfer(x, hub, &p, hub->ctrlBuf)) return false;
    const uint16_t* w = (const uint16_t*) hub->ctrlBuf;
    *status = w[0];
    *change = w[1];
    return true;
}

static bool HubPortFeature(XHCI* x, XHCIDevice* hub, uint32_t port,
                           uint8_t request, uint16_t feature) {
    return XHCI_SendRequest(x, hub, 0x23, request, feature, (uint16_t) port);
}

static void HubQueue(XHCI* x, XHCIDevice* d) {
    XHCI_QueueIntr(x, d, d->hubRing, &d->hubEnq, &d->hubCycle, d->hubDci, d->hubBuf, d->hubLen);
}

// Status-change bitmap: bit n = port n changed (bit 0 = hub itself). Only sets flags.
void HubEvent(XHCI* x, XHCIDevice* d, uint32_t code) {
    if (code != 1 && code != 13) {
        print("USB: hub transfer error, code %u\n", code);
        d->hubActive  = false;
        d->hubRecover = true;
        return;
    }
    uint32_t map = d->hubBuf[0] | (d->hubBuf[1] << 8) | (d->hubBuf[2] << 16) |
                   ((uint32_t) d->hubBuf[3] << 24);
    d->hubPending |= map & d->hubMask;
    HubQueue(x, d);
}

// Configures the hub's status-change endpoint. AddIntrEndpoint picks the Hub
// flag, port count and TT think time from the device and ttt.
static bool StartHub(XHCI* x, XHCIDevice* d, const USBIntrEp* e, uint32_t ttt) {
    d->isHub = true;
    if (!XHCI_AddIntrEndpoint(x, d, e, ttt, &d->hubRing, &d->hubBuf, &d->hubDci)) return false;
    d->hubCycle = 1;
    d->hubLen   = e->epMaxPacket;
    return true;
}

bool HubSetup(XHCI* x, XHCIDevice* d) {
    if (d->speed >= 4) { print("USB: SuperSpeed hubs are not supported yet\n"); return false; }
    if (d->depth >= 5) { print("USB: hubs nested too deep\n");                    return false; }

    uint16_t total;
    if (!XHCI_ReadConfigDescriptor(x, d, &total)) return false;
    USBIntrEp ep;
    if (!FindIntrEp(d->ctrlBuf, total, USB_CLASS_HUB, USB_ANY, USB_ANY, &ep)) {
        print("USB: hub has no status-change endpoint\n");
        return false;
    }
    if (!XHCI_SendRequest(x, d, 0x00, USB_REQ_SET_CONFIGURATION, ep.configValue, 0)) return false;

    USBSetupPacket p = {
        .bmRequestType = 0xA0,
        .bRequest      = USB_REQ_GET_DESCRIPTOR,
        .wValue        = USB_DESC_HUB << 8,
        .wIndex        = 0,
        .wLength       = 9,
    };
    if (!XHCI_ControlTransfer(x, d, &p, d->ctrlBuf)) return false;
    const uint8_t* h = d->ctrlBuf;
    uint32_t ports   = h[2];
    uint32_t chars   = h[3] | (h[4] << 8);
    uint32_t pwrGood = h[5];
    if (ports == 0) return false;
    if (ports > 15) ports = 15;

    d->hubPorts = ports;
    d->hubMask  = ((1u << (ports + 1)) - 1) & ~1u;
    if (!StartHub(x, d, &ep, (chars >> 5) & 3)) return false;

    for (uint32_t port = 1; port <= ports; port++)
        (void) HubPortFeature(x, d, port, USB_REQ_SET_FEATURE, HUB_FEAT_PORT_POWER);
    DelayMs(pwrGood * 2 + 20);

    d->hubActive  = true;
    d->hubPending = d->hubMask;
    HubQueue(x, d);
    print("USB: hub ready, %u ports (depth %u)\n", ports, d->depth);
    return true;
}

static void EnumerateHubPort(XHCI* x, XHCIDevice* hub, uint32_t port) {
    uint16_t status, change;

    DelayMs(100);
    if (!HubGetPortStatus(x, hub, port, &status, &change) || !(status & HUB_PS_CONNECTION)) return;

    if (!HubPortFeature(x, hub, port, USB_REQ_SET_FEATURE, HUB_FEAT_PORT_RESET)) return;
    bool done = false;
    for (int i = 0; i < 50 && !done; i++) {
        DelayMs(10);
        if (!HubGetPortStatus(x, hub, port, &status, &change)) return;
        done = (change & HUB_PC_RESET) != 0;
    }
    if (!done) { print("USB: hub port %u reset timed out\n", port); return; }

    (void) HubPortFeature(x, hub, port, USB_REQ_CLEAR_FEATURE, HUB_FEAT_C_PORT_BASE + 4);
    (void) HubPortFeature(x, hub, port, USB_REQ_CLEAR_FEATURE, HUB_FEAT_C_PORT_BASE + 0);
    if (!(status & HUB_PS_ENABLE)) {
        print("USB: hub port %u not enabled after reset\n", port);
        return;
    }
    DelayMs(10);

    uint32_t speed = (status & HUB_PS_HIGH_SPEED) ? 3 : (status & HUB_PS_LOW_SPEED) ? 2 : 1;
    print("USB: hub port %u enabled, speed id %u\n", port, speed);
    XHCI_BringUpDevice(x, hub->port, speed, hub, port);
}

// Compares what the hub port says with what we know and fixes the difference.
static void ServiceHubPort(XHCI* x, XHCIDevice* hub, uint32_t port) {
    if (port == 0 || port > 15) return;

    uint16_t status, change;
    if (!HubGetPortStatus(x, hub, port, &status, &change)) return;

    for (uint32_t n = 0; n < 5; n++)
        if (change & (1u << n))
            (void) HubPortFeature(x, hub, port, USB_REQ_CLEAR_FEATURE, HUB_FEAT_C_PORT_BASE + n);

    bool connected = (status & HUB_PS_CONNECTION) != 0;
    uint32_t child = hub->childSlot[port - 1];
    if (child && !x->devs[child]) child = 0;
    if (child && (!connected || (change & HUB_PC_CONNECTION))) {
        print("USB: device removed from hub port %u\n", port);
        XHCI_TeardownDevice(x, x->devs[child]);
        child = 0;
    }
    if (!child && connected) {
        print("USB: device connected on hub port %u\n", port);
        EnumerateHubPort(x, hub, port);
    }
}

void ServiceHubs(XHCI* x) {
    for (uint32_t s = 1; s <= x->maxSlots; s++) {
        XHCIDevice* d = x->devs[s];
        if (!d || !d->isHub) continue;
        while (d->hubPending) {
            uint32_t port = (uint32_t) __builtin_ctz(d->hubPending);
            d->hubPending &= ~(1u << port);
            ServiceHubPort(x, d, port);
            if (x->devs[s] != d) break;
        }
    }
}
