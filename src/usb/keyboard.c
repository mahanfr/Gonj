#include "../io/register.h"
#include "../graphics/basic_graphics.h"
#include "xhci.h"
#include "../memory.h"

// Queues one Normal TRB for the next 8-byte report and rings the endpoint doorbell.
static void KbdQueue(XHCI* x, XHCIDevice* d) {
    MEM_Set(d->kbdBuf, 0, 8);
    XHCI_RingPush(d->kbdRing, &d->kbdEnq, &d->kbdCycle, (uint64_t) d->kbdBuf, 8,
             (TRB_NORMAL << 10) | TRB_ISP | TRB_IOC);
    Barrier();
    Wr32(x->db, 4 * d->slotId, d->kbdDci);
}

// A report arrived (or the transfer failed).
void USB_KeyboardEvent(XHCI* x, XHCIDevice* d, uint32_t code) {
    if (code != 1 && code != 13) {
        print("KBD: transfer error, code %u (endpoint halted, not re-armed)\n", code);
        return;
    }
    const uint8_t* r = d->kbdBuf;
    print("KBD: %02X %02X %02X %02X %02X %02X %02X %02X\n",
          r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7]);
    KbdQueue(x, d);
}

// Reads the full configuration descriptor, locates a HID boot keyboard and
// puts both the device and the keyboard interface into the state we want.
bool USB_SetupKeyboard(XHCI* x, XHCIDevice* d) {
    uint8_t* buf = d->ctrlBuf;

    // 9 bytes first to learn wTotalLength, then the whole thing
    if (!XHCI_GetDescriptor(x, d, USB_DESC_CONFIG, 0, sizeof(USBConfigDescriptor), buf)) return false;
    uint16_t total = ((USBConfigDescriptor*) buf)->wTotalLength;
    if (total < sizeof(USBConfigDescriptor) || total > MEM_FRAME_SIZE) {
        print("USB: bad config descriptor length %u\n", total);
        return false;
    }
    if (!XHCI_GetDescriptor(x, d, USB_DESC_CONFIG, 0, total, buf)) return false;

    USBBootKeyboard kbd;
    if (!USB_FindBootKeyboard(buf, total, &kbd)) {
        print("USB: no HID boot keyboard on this device\n");
        return false;
    }
    print("USB: HID boot keyboard: config %u, interface %u, ep %X, mps %u, interval %u\n",
          kbd.configValue, kbd.interfaceNumber, kbd.epAddress, kbd.epMaxPacket, kbd.epInterval);

    if (!XHCI_SendRequest(x, d, 0x00, USB_REQ_SET_CONFIGURATION, kbd.configValue, 0)) return false;
    if (!XHCI_SendRequest(x, d, 0x21, HID_REQ_SET_PROTOCOL, 0, kbd.interfaceNumber)) return false;   // 0 = boot
    if (!XHCI_SendRequest(x, d, 0x21, HID_REQ_SET_IDLE, 0, kbd.interfaceNumber))
        print("USB: SET_IDLE rejected (allowed by the spec, ignoring)\n");

    d->kbd    = kbd;
    d->hasKbd = true;
    print("USB: keyboard configured (boot protocol)\n");
    return true;
}

// Adds the keyboard's interrupt IN endpoint to the device and starts
// receiving reports.
bool USB_StartKeyboard(XHCI* x, XHCIDevice* d) {
    const USBBootKeyboard* k = &d->kbd;
    uint32_t dci = (k->epAddress & 0xF) * 2 + ((k->epAddress & 0x80) ? 1 : 0);

    d->kbdRing = XHCI_DmaAlloc(1, x->s64);
    d->kbdBuf  = XHCI_DmaAlloc(1, x->s64);
    if (!d->kbdRing || !d->kbdBuf) return false;
    d->kbdCycle = 1;
    d->kbdDci   = dci;
    d->kbdRing[RING_TRBS - 1].param   = (uint64_t) d->kbdRing;
    d->kbdRing[RING_TRBS - 1].control = (TRB_LINK << 10) | TRB_TC;

    // Input context: add the slot context (A0) and this endpoint (A<dci>)
    MEM_Set(d->inCtx, 0, MEM_FRAME_SIZE);
    volatile uint32_t* icc = XHCI_Ctx(x, d->inCtx, 0);
    icc[1] = (1u << 0) | (1u << dci);

    // Slot context: copy the controller's current one, raise "context entries" to our DCI
    volatile uint32_t* inSlot  = XHCI_Ctx(x, d->inCtx, 1);
    volatile uint32_t* outSlot = XHCI_Ctx(x, d->devCtx, 0);
    for (uint32_t i = 0; i < x->ctxSize / 4; i++) inSlot[i] = outSlot[i];
    inSlot[0] = (inSlot[0] & ~(0x1Fu << 27)) | (dci << 27);

    // Endpoint context: interrupt IN (type 7), CErr 3
    volatile uint32_t* ep = XHCI_Ctx(x, d->inCtx, dci + 1);
    ep[0] = XHCI_EpInterval(d->speed, k->epInterval) << 16;
    ep[1] = (3u << 1) | (7u << 3) | ((uint32_t) k->epMaxPacket << 16);
    ep[2] = (uint32_t)(uint64_t) d->kbdRing | 1;             // dequeue cycle state = 1
    ep[3] = (uint32_t)((uint64_t) d->kbdRing >> 32);
    ep[4] = 8 | (8u << 16);                                  // avg TRB length | max ESIT payload

    uint32_t code, slot;
    XHCI_CmdSubmit(x, (uint64_t) d->inCtx, 0, (TRB_CMD_CONF_ENDPOINT << 10) | (d->slotId << 24));
    if (!XHCI_CmdWait(x, &code, &slot) || code != 1) {
        print("xHCI: Configure Endpoint failed, code %u\n", code);
        return false;
    }

    volatile uint32_t* outEp = XHCI_Ctx(x, d->devCtx, dci);
    print("xHCI: keyboard endpoint DCI %u configured, state %u (1 = running)\n", dci, outEp[0] & 7);

    d->kbdActive = true;
    KbdQueue(x, d);
    return true;
}
