#include "xhci.h"
#include <stdint.h>
#include "../graphics/basic_graphics.h"
#include "../memory.h"
#include "../memory/heap.h"
#include "../memory/vmm.h"
#include "../paging/page_frame_allocator.h"
#include "../io/register.h"
#include "keyboard.h"
#include "usb.h"

static XHCI* g_xhci;

// Returns a pointer to the dwords of context entry `index` (entries are
// ctxSize bytes: 32 or 64, depending on HCCPARAMS1.CSZ).
volatile uint32_t* XHCI_Ctx(XHCI* x, void* base, uint32_t index) {
    return (volatile uint32_t*)((uint8_t*) base + (uint64_t) index * x->ctxSize);
}

// Pops the next event TRB (if its cycle bit matches) and advances ERDP.
bool XHCI_NextEvent(XHCI* x, XHCI_TRB* out, uint32_t timeoutMs) {
    for (uint32_t i = 0;; i++) {
        volatile XHCI_TRB* t = &x->evRing[x->evDeq];
        uint32_t ctl = t->control;
        if ((ctl & 1) == x->evCycle) {
            Barrier();
            out->param   = t->param;
            out->status  = t->status;
            out->control = ctl;
            if (++x->evDeq == RING_TRBS) { x->evDeq = 0; x->evCycle ^= 1; }
            Wr64(x->rt, RT_ERDP, (uint64_t) &x->evRing[x->evDeq] | (1u << 3)); // bit 3 = clear EHB
            return true;
        }
        if (i >= timeoutMs) return false;
        DelayMs(1);
    }
}

// Routes one event to wherever its waiter will look for it.
void XHCI_HandleEvent(XHCI* x, const XHCI_TRB* ev) {
    switch (TRB_TYPE(ev->control)) {
    case EVT_CMD_DONE:
        x->cmdCode = ev->status >> 24;
        x->cmdSlot = ev->control >> 24;
        x->cmdDone = true;
        break;
    case EVT_TRANSFER: {
        uint32_t slot = ev->control >> 24;
        uint32_t dci  = (ev->control >> 16) & 0x1F;
        XHCIDevice* d = x->devs[slot];
        if (!d) break;

        if (d->kbdActive && dci == d->kbdDci) {
            USB_KeyboardEvent(x, d, ev->status >> 24);
            break;
        }
        XferResult* r = &d->xfer[dci];
        r->trb      = ev->param;
        r->code     = ev->status >> 24;
        r->residual = ev->status & 0xFFFFFF;
        r->done     = true;
        break;
    }
    case EVT_PORT_STATUS: {
        uint32_t port = (uint32_t)((ev->param >> 24) & 0xFF);
        if (port >= 1 && port <= x->maxPorts) x->portPending[port - 1] = true;
        break;
    }
    default:
        break;
    }
}

// Drains every pending event through HandleEvent.
void XHCI_PumpEvents(XHCI* x) {
    XHCI_TRB ev;
    while (XHCI_NextEvent(x, &ev, 0)) XHCI_HandleEvent(x, &ev);
}

// Allocates zeroed, page-aligned, physically contiguous DMA memory
// (RAM is identity-mapped, so the pointer is also the physical address).
void* XHCI_DmaAlloc(uint64_t pages, bool s64) {
    void* p = PFA_RequestContiguous(pages, s64 ? 0 : 0x100000000ULL);
    if (p) MEM_Set(p, 0, pages * MEM_FRAME_SIZE);
    return p;
}

void XHCI_DmaFree(volatile void *p) {
    if (p) PFA_FreePage((void*) p);
}

// Waits for the next Command Completion Event. Hotplug events are skipped.
bool XHCI_CmdWait(XHCI* x, uint32_t* code, uint32_t* slot) {
    for (uint32_t i = 0; i < 2000; i++) {
        XHCI_PumpEvents(x);
        if (x->cmdDone) {
            x->cmdDone = false;
            *code = x->cmdCode;
            *slot = x->cmdSlot;
            return true;
        }
        DelayMs(1);
    }
    return false;
}

// Waits for the transfer event that belongs to finalTrb. Events for earlier
// TRBs of the same transfer (e.g. a short data stage) are accepted and skipped;
// an error code on any of them fails the transfer.
bool XHCI_XferWait(XHCI* x, XferResult* r, uint64_t finalTrb, uint32_t timeoutMs) {
    for (uint32_t i = 0; i < timeoutMs; i++) {
        XHCI_PumpEvents(x);
        if (r->done) {
            r->done = false;
            if (r->code != 1 && r->code != 13) {
                print("xHCI: transfer error, code %u\n", r->code);
                return false;
            }
            if (r->trb == finalTrb) return true;
        }
        DelayMs(1);
    }
    print("xHCI: transfer timed out\n");
    return false;
}

// Queues one TRB on a ring that ends in a link TRB, flipping the producer
// cycle bit on wrap. Returns the TRB so the caller can match its event.
volatile XHCI_TRB* XHCI_RingPush(volatile XHCI_TRB* ring, uint32_t* enq, uint32_t* cycle,
                                   uint64_t param, uint32_t status, uint32_t control) {
    volatile XHCI_TRB* t = &ring[*enq];
    t->param  = param;
    t->status = status;
    Barrier();
    t->control = control | *cycle;

    if (++*enq == RING_TRBS - 1) {
        ring[*enq].control = (TRB_LINK << 10) | TRB_TC | *cycle;
        *cycle ^= 1;
        *enq = 0;
    }
    return t;
}

// Queues one command TRB, handles the link-TRB wrap and rings doorbell 0.
void XHCI_CmdSubmit(XHCI* x, uint64_t param, uint32_t status, uint32_t control) {
    XHCI_RingPush(x->cmdRing, &x->cmdEnq, &x->cmdCycle, param, status, control);
    Barrier();
    Wr32(x->db, 0, 0);
}

// Converts a descriptor bInterval into the xHCI endpoint context interval
// exponent. Speed IDs: 1 = FS, 2 = LS, 3 = HS, 4+ = SS.
uint32_t XHCI_EpInterval(uint32_t speed, uint32_t bInterval) {
    if (bInterval == 0) bInterval = 1;
    if (speed >= 3) {                              // HS/SS: already an exponent (2^(n-1) microframes)
        if (bInterval > 16) bInterval = 16;
        return bInterval - 1;
    }
    uint32_t uframes = bInterval * 8;              // LS/FS: milliseconds -> microframes
    uint32_t exp = 31 - (uint32_t) __builtin_clz(uframes);
    if (exp < 3)  exp = 3;
    if (exp > 10) exp = 10;
    return exp;
}


// Runs one control transfer on EP0. buf must be DMA memory.
bool XHCI_ControlTransfer(XHCI* x, XHCIDevice* d, const USBSetupPacket* setup, void* buf) {
    bool hasData = setup->wLength != 0;
    bool in      = (setup->bmRequestType & 0x80) != 0;

    uint64_t setupParam;
    MEM_Copy(&setupParam, setup, 8);

    XferResult* r = &d->xfer[1];
    r->done = false;

    // transfer type: none / OUT / IN
    uint32_t trt = !hasData ? 0 : (in ? 3 : 2);
    XHCI_RingPush(d->ep0Ring, &d->ep0Enq, &d->ep0Cycle, setupParam, 8,
             (TRB_SETUP << 10) | TRB_IDT | (trt << 16));

    if (hasData) {
        XHCI_RingPush(d->ep0Ring, &d->ep0Enq, &d->ep0Cycle, (uint64_t) buf, setup->wLength,
                 (TRB_DATA << 10) | TRB_ISP | (in ? TRB_DIR_IN : 0));
    }

    volatile XHCI_TRB* status = XHCI_RingPush(d->ep0Ring, &d->ep0Enq, &d->ep0Cycle, 0, 0,
             (TRB_STATUS << 10) | TRB_IOC | ((hasData && in) ? 0 : TRB_DIR_IN));

    Barrier();
    Wr32(x->db, 4 * d->slotId, 1);
    return XHCI_XferWait(x, r, (uint64_t) status, 1000);
}

bool XHCI_GetDescriptor(XHCI* x, XHCIDevice* d, uint8_t type, uint8_t index,
                          uint16_t len, void* buf) {
    USBSetupPacket p = {
        .bmRequestType = 0x80,
        .bRequest      = USB_REQ_GET_DESCRIPTOR,
        .wValue        = (uint16_t)((type << 8) | index),
        .wIndex        = 0,
        .wLength       = len,
    };
    return XHCI_ControlTransfer(x, d, &p, buf);
}

bool XHCI_SendRequest(XHCI* x, XHCIDevice* d, uint8_t reqType, uint8_t req,
                        uint16_t value, uint16_t index) {
    USBSetupPacket p = {
        .bmRequestType = reqType,
        .bRequest      = req,
        .wValue        = value,
        .wIndex        = index,
        .wLength       = 0,
    };
    return XHCI_ControlTransfer(x, d, &p, NULL);
}

bool XHCI_DisableSlot(XHCI* x, uint32_t slotId) {
    uint32_t code, slot;
    XHCI_CmdSubmit(x, 0, 0, (TRB_CMD_DISABLE_SLOT << 10) | (slotId << 24));
    if (!XHCI_CmdWait(x, &code, &slot)) return false;
    return code == 1 || code == 11;
}

// Resets a port and waits until it is enabled. PORTSC mixes RW1C bits
// (PED, change bits) with plain RW bits, so every write goes through
// PORTSC_KEEP.
bool XHCI_PortReset(XHCI* x, uint32_t port) {
    uint32_t off = OP_PORTSC(port);

    uint32_t sc = Rd32(x->op, off);
    Wr32(x->op, off, (sc & PORTSC_KEEP) | PORTSC_CHANGES);

    sc = Rd32(x->op, off);
    Wr32(x->op, off, (sc & PORTSC_KEEP) | PORTSC_PR);
    if (!WaitReg(x->op, off, PORTSC_PRC, PORTSC_PRC, 500)) return false;

    sc = Rd32(x->op, off);
    Wr32(x->op, off, (sc & PORTSC_KEEP) | PORTSC_PRC);
    DelayMs(10);

    sc = Rd32(x->op, off);
    return (sc & PORTSC_CCS) && (sc & PORTSC_PED);
}

void XHCI_TeardownDevice(XHCI* x, XHCIDevice* d) {
    uint32_t slotId = d->slotId;
    d->kbdActive  = false;
    d->kbdRecover = false;

    bool ok = XHCI_DisableSlot(x, slotId);

    x->dcbaa[slotId] = 0;
    x->devs[slotId]  = NULL;
    if (d->hasKbd) USB_KeyboardReset();

    if (!ok) {
        print("USB: Disable Slot %u failed, leaking its memory\n", slotId);
        return;
    }
    XHCI_DmaFree(d->devCtx);  XHCI_DmaFree(d->inCtx);   XHCI_DmaFree(d->ep0Ring);
    XHCI_DmaFree(d->ctrlBuf); XHCI_DmaFree(d->kbdRing); XHCI_DmaFree(d->kbdBuf);
    MEM_Free(d);
    print("USB: slot %u released (free memory %llu KiB)\n", slotId,
          (unsigned long long)(PFA_GetFreeMemorySize() / 1024));
}

XHCIDevice* XHCI_DeviceOnPort(XHCI* x, uint32_t port) {
    for (uint32_t s = 1; s <= x->maxSlots; s++)
        if (x->devs[s] && x->devs[s]->port == port) return x->devs[s];
    return NULL;
}


// Asks the controller for a device slot. Returns the slot ID, or 0 on failure.
static uint32_t EnableSlot(XHCI* x) {
    uint32_t code, slot;
    XHCI_CmdSubmit(x, 0, 0, TRB_CMD_ENABLE_SLOT << 10);
    if (!XHCI_CmdWait(x, &code, &slot)) { print("xHCI: Enable Slot timed out\n"); return 0; }
    if (code != 1) { print("xHCI: Enable Slot failed, code %u\n", code); return 0; }
    return slot;
}


// Default EP0 max packet size by port speed ID. Full speed is a guess
// (8/16/32/64 are all legal); it gets corrected after the first descriptor read.
static uint32_t DefaultEp0Mps(uint32_t speed) {
    switch (speed) {
        case 2:  return 8;
        case 1:  return 64;
        case 3:  return 64;
        default: return 512;
    }
}

// Updates EP0's max packet size in the controller's copy of the endpoint context.
static bool EvaluateEp0(XHCI* x, XHCIDevice* d, uint32_t mps) {
    MEM_Set(d->inCtx, 0, MEM_FRAME_SIZE);
    volatile uint32_t* icc  = XHCI_Ctx(x, d->inCtx, 0);
    volatile uint32_t* inEp = XHCI_Ctx(x, d->inCtx, 2);
    volatile uint32_t* outEp = XHCI_Ctx(x, d->devCtx, 1);

    icc[1] = 1u << 1;
    for (uint32_t i = 0; i < x->ctxSize / 4; i++) inEp[i] = outEp[i];
    inEp[1] = (inEp[1] & 0xFFFFu) | (mps << 16);

    uint32_t code, slot;
    XHCI_CmdSubmit(x, (uint64_t) d->inCtx, 0, (TRB_CMD_EVAL_CONTEXT << 10) | (d->slotId << 24));
    if (!XHCI_CmdWait(x, &code, &slot) || code != 1) {
        print("xHCI: Evaluate Context failed, code %u\n", code);
        return false;
    }
    d->ep0Mps = mps;
    return true;
}

// Reads the device descriptor (8 bytes first, to learn EP0's real max packet
// size) and prints it.
static bool IdentifyDevice(XHCI* x, XHCIDevice* d) {
    USBDeviceDescriptor* dd = (USBDeviceDescriptor*) d->ctrlBuf;

    if (!XHCI_GetDescriptor(x, d, USB_DESC_DEVICE, 0, 8, dd)) return false;

    uint32_t mps = d->speed >= 4 ? (1u << dd->bMaxPacketSize0) : dd->bMaxPacketSize0;
    if (mps != d->ep0Mps && !EvaluateEp0(x, d, mps)) return false;

    if (!XHCI_GetDescriptor(x, d, USB_DESC_DEVICE, 0, sizeof(USBDeviceDescriptor), dd)) return false;

    print("USB device: VID %X PID %X, class %u, bcdUSB %X, ep0 mps %u, %u config(s)\n",
          dd->idVendor, dd->idProduct, dd->bDeviceClass, dd->bcdUSB,
          d->ep0Mps, dd->bNumConfigurations);
    return true;
}

// Builds the device/input contexts and EP0 transfer ring for a slot, then
// issues Address Device (the controller sends SET_ADDRESS for us).
static bool AddressDevice(XHCI* x, uint32_t slotId, uint32_t port, uint32_t speed) {
    XHCIDevice* dev = MEM_Malloc(sizeof(XHCIDevice));
    if (!dev) return false;
    MEM_Set(dev, 0, sizeof(XHCIDevice));
    x->devs[slotId] = dev;
    dev->slotId  = slotId;
    dev->port    = port;
    dev->speed   = speed;
    dev->devCtx  = XHCI_DmaAlloc(1, x->s64);
    dev->inCtx   = XHCI_DmaAlloc(1, x->s64);
    dev->ep0Ring = XHCI_DmaAlloc(1, x->s64);
    dev->ctrlBuf = XHCI_DmaAlloc(1, x->s64);
    dev->ep0Mps  = DefaultEp0Mps(speed);
    if (!dev->devCtx || !dev->inCtx || !dev->ep0Ring || !dev->ctrlBuf) return false;

    // EP0 transfer ring: 255 TRBs + link TRB back to the start
    dev->ep0Cycle = 1;
    dev->ep0Ring[RING_TRBS - 1].param   = (uint64_t) dev->ep0Ring;
    dev->ep0Ring[RING_TRBS - 1].control = (TRB_LINK << 10) | TRB_TC;

    // Input control context: add slot context (A0) and EP0 context (A1)
    volatile uint32_t* icc = XHCI_Ctx(x, dev->inCtx, 0);
    icc[0] = 0;
    icc[1] = (1u << 0) | (1u << 1);

    // Slot context: speed, one valid endpoint context, root hub port (1-based)
    volatile uint32_t* slot = XHCI_Ctx(x, dev->inCtx, 1);
    slot[0] = (speed << 20) | (1u << 27);
    slot[1] = (port + 1) << 16;

    // EP0 context (DCI 1): control endpoint, CErr 3, ring pointer + dequeue cycle state
    volatile uint32_t* ep0 = XHCI_Ctx(x, dev->inCtx, 2);
    ep0[1] = (3u << 1) | (4u << 3) | (dev->ep0Mps << 16);
    ep0[2] = (uint32_t)(uint64_t) dev->ep0Ring | 1;
    ep0[3] = (uint32_t)((uint64_t) dev->ep0Ring >> 32);
    ep0[4] = 8;

    x->dcbaa[slotId] = (uint64_t) dev->devCtx;

    uint32_t code, evSlot;
    XHCI_CmdSubmit(x, (uint64_t) dev->inCtx, 0, (TRB_CMD_ADDRESS_DEVICE << 10) | (slotId << 24));
    if (!XHCI_CmdWait(x, &code, &evSlot)) { print("xHCI: Address Device timed out\n"); return false; }
    if (code != 1) { print("xHCI: Address Device failed, code %u\n", code); return false; }

    DelayMs(5);

    volatile uint32_t* outSlot = XHCI_Ctx(x, dev->devCtx, 0);
    volatile uint32_t* outEp0  = XHCI_Ctx(x, dev->devCtx, 1);
    print("xHCI: slot %u addressed: usb addr %u, slot state %u, ep0 state %u\n",
          slotId, outSlot[3] & 0xFF, outSlot[3] >> 27, outEp0[0] & 7);
    return true;
}

// Brings one connected port from "device present" to "addressed device".
static void EnumeratePort(XHCI* x, uint32_t port, bool forceReset) {
    uint32_t sc = Rd32(x->op, OP_PORTSC(port));
    if (!(sc & PORTSC_CCS)) return;

    // USB3 ports come up enabled after link training; USB2 ports need a reset.
    if ((forceReset || !(sc & PORTSC_PED)) && !XHCI_PortReset(x, port)) {
        print("xHCI: port %u reset failed\n", port + 1);
        return;
    }

    sc = Rd32(x->op, OP_PORTSC(port));
    uint32_t speed = (sc >> 10) & 0xF;
    print("xHCI: port %u enabled, speed id %u\n", port + 1, speed);

    XHCI_PumpEvents(x);

    uint32_t slot = EnableSlot(x);
    if (slot == 0) return;
    if (!AddressDevice(x, slot, port, speed)) {
        if (x->devs[slot]) XHCI_TeardownDevice(x, x->devs[slot]);
        else               (void) XHCI_DisableSlot(x, slot);
        return;
    }

    XHCIDevice* dev = x->devs[slot];
    if (!IdentifyDevice(x, dev)) {
        XHCI_TeardownDevice(x, x->devs[slot]);
        return;
    }
    if (!USB_KeyboardSetup(x, dev)) {
        if (!dev->noKbd) XHCI_TeardownDevice(x, dev);
        return;
    }
    if (!USB_KeyboardStart(x, dev)) XHCI_TeardownDevice(x, dev);
}

// Maps the controller, resets it, builds the DCBAA, command ring and
static void ServicePort(XHCI* x, uint32_t port) {
    uint32_t sc = Rd32(x->op, OP_PORTSC(port));
    // Ack only the change bits we saw. A change that arrives later will raise
    // a new event, but only if its bit is clear, so acking matters.
    Wr32(x->op, OP_PORTSC(port), (sc & PORTSC_KEEP) | (sc & PORTSC_CHANGES));

    bool connected = (sc & PORTSC_CCS) != 0;
    bool force     = x->portForceReset[port];
    x->portForceReset[port] = false;

    XHCIDevice* d = XHCI_DeviceOnPort(x, port);
    if (d && (!connected || (sc & PORTSC_CSC))) {
        print("USB: device removed from port %u\n", port + 1);
        XHCI_TeardownDevice(x, d);
        d = NULL;
    }
    if (!d && connected) {
        print("USB: device connected on port %u\n", port + 1);
        DelayMs(100);
        EnumeratePort(x, port, force);
    }
}

void XHCI_ServicePorts(XHCI *x) {
    for (uint32_t p = 0; p < x->maxPorts; p++) {
        if (!x->portPending[p]) continue;
        x->portPending[p] = false;
        ServicePort(x, p);
    }
}

static void ServiceDevices(XHCI* x) {
    for (uint32_t s = 1; s <= x->maxSlots; s++) {
        XHCIDevice* d = x->devs[s];
        if (!d || !d->kbdRecover) continue;

        // Unplugged: the port event tears the device down, nothing to recover.
        if (!(Rd32(x->op, OP_PORTSC(d->port)) & PORTSC_CCS)) { d->kbdRecover = false; continue; }

        if (++d->kbdFailures <= 3 && USB_KeyboardRecover(x, d)) continue;

        // Endpoint recovery isn't working: kill the slot and re-enumerate with a port reset.
        uint32_t port = d->port;
        print("USB: recovery failed, resetting port %u\n", port + 1);
        XHCI_TeardownDevice(x, d);
        x->portForceReset[port] = true;
        x->portPending[port]    = true;
    }
}

// Drains the event ring. Call regularly until MSI replaces polling.
void XHCI_Poll(void) {
    XHCI* x = g_xhci;
    if (!x || x->serviceing) return;

    XHCI_PumpEvents(x);
    USB_KeyboardTick();

    x->serviceing = true;
    XHCI_ServicePorts(x);
    ServiceDevices(x);
    x->serviceing = false;
}

// event ring, starts it, sends a NOOP command and lists connected ports.
bool XHCI_Init(PCIDeviceHeader* pci) {
    uint64_t barSize;
    uint64_t barPhys = PCI_ReadBar(pci, 0, &barSize);
    if (barPhys == 0 || barSize == 0) return false;

    volatile uint16_t* pciCmd = &pci->command;
    *pciCmd |= (1u << 1) | (1u << 2);

    XHCI* x = MEM_Malloc(sizeof(XHCI));
    if (!x) return false;
    MEM_Set(x, 0, sizeof(XHCI));
    x->pci = pci;

    x->cap = VMM_MapMMIO(barPhys, barSize);
    if (!x->cap) return false;

    uint32_t capLen = x->cap[CAP_CAPLENGTH];
    uint32_t hcs1 = Rd32(x->cap, CAP_HCSPARAMS1);
    uint32_t hcs2 = Rd32(x->cap, CAP_HCSPARAMS2);
    uint32_t hcc1 = Rd32(x->cap, CAP_HCCPARAMS1);

    x->op = x->cap + capLen;
    x->rt = x->cap + (Rd32(x->cap, CAP_RTSOFF) & ~0x1Fu);
    x->db = x->cap + (Rd32(x->cap, CAP_DBOFF)  & ~0x3u);
    x->maxSlots = hcs1 & 0xFF;
    x->maxPorts = hcs1 >> 24;
    x->s64      = hcc1 & 1;
    x->ctxSize  = (hcc1 & (1u << 2)) ? 64 : 32;

    // Take the controller from whoever used it (firmware) and reset it.
    if (!WaitReg(x->op, OP_USBSTS, STS_CNR, 0, 1000)) return false;
    if (!(Rd32(x->op, OP_USBSTS) & STS_HCH)) {
        Wr32(x->op, OP_USBCMD, Rd32(x->op, OP_USBCMD) & ~CMD_RS);
        if (!WaitReg(x->op, OP_USBSTS, STS_HCH, STS_HCH, 100)) return false;
    }
    Wr32(x->op, OP_USBCMD, CMD_HCRST);
    if (!WaitReg(x->op, OP_USBCMD, CMD_HCRST, 0, 1000)) return false;
    if (!WaitReg(x->op, OP_USBSTS, STS_CNR, 0, 1000))   return false;
    if (!(Rd32(x->op, OP_PAGESIZE) & 1)) return false;

    Wr32(x->op, OP_CONFIG, x->maxSlots);

    // Device context base address array (+ scratchpad buffers if requested)
    x->dcbaa = XHCI_DmaAlloc(1, x->s64);
    if (!x->dcbaa) return false;
    uint32_t spb = (((hcs2 >> 21) & 0x1F) << 5) | ((hcs2 >> 27) & 0x1F);
    if (spb) {
        uint64_t* arr = XHCI_DmaAlloc(1, x->s64);
        if (!arr) return false;
        for (uint32_t i = 0; i < spb; i++) {
            void* page = XHCI_DmaAlloc(1, x->s64);
            if (!page) return false;
            arr[i] = (uint64_t) page;
        }
        x->dcbaa[0] = (uint64_t) arr;
    }
    Wr64(x->op, OP_DCBAAP, (uint64_t) x->dcbaa);

    // Command ring: 255 TRBs + a link TRB back to the start
    x->cmdRing = XHCI_DmaAlloc(1, x->s64);
    if (!x->cmdRing) return false;
    x->cmdCycle = 1;
    x->cmdRing[RING_TRBS - 1].param   = (uint64_t) x->cmdRing;
    x->cmdRing[RING_TRBS - 1].control = (TRB_LINK << 10) | TRB_TC;
    Wr64(x->op, OP_CRCR, (uint64_t) x->cmdRing | 1);

    // Event ring: one segment of 256 TRBs
    x->evRing = XHCI_DmaAlloc(1, x->s64);
    XHCI_ERSTEntry* erst = XHCI_DmaAlloc(1, x->s64);
    if (!x->evRing || !erst) return false;
    x->evCycle = 1;
    erst[0].base = (uint64_t) x->evRing;
    erst[0].size = RING_TRBS;
    Wr32(x->rt, RT_ERSTSZ, 1);
    Wr64(x->rt, RT_ERDP, (uint64_t) x->evRing);
    Wr64(x->rt, RT_ERSTBA, (uint64_t) erst);

    // Run (polling for now, so no INTE / IMAN.IE)
    Wr32(x->op, OP_USBCMD, CMD_RS);
    if (!WaitReg(x->op, OP_USBSTS, STS_HCH, 0, 100)) return false;

    XHCI_CmdSubmit(x, 0, 0, TRB_CMD_NOOP << 10);
    uint32_t code, slot;
    if (!XHCI_CmdWait(x, &code, &slot)) { print("xHCI: NOOP timed out\n"); return false; }
    print("xHCI: NOOP completion code %u\n", code);

    DelayMs(50);
    for (uint32_t i = 0; i < x->maxPorts; i++) {
        uint32_t sc = Rd32(x->op, OP_PORTSC(i));
        if (!(sc & PORTSC_PP))
            Wr32(x->op, OP_PORTSC(i), (sc & PORTSC_KEEP) | PORTSC_PP);
        x->portPending[i] = true;
    }

    g_xhci = x;
    XHCI_Poll();
    print("xHCI: %u slots, %u ports\n", x->maxSlots, x->maxPorts);
    return true;
}
