#include "xhci.h"
#include <stdint.h>
#include "../apic/apic.h"
#include "../graphics/basic_graphics.h"
#include "../memory.h"
#include "../memory/heap.h"
#include "../memory/vmm.h"
#include "../paging/page_frame_allocator.h"
#include "../scheduling/pit.h"
#include "usb.h"

// capability registers
#define CAP_CAPLENGTH   0x00
#define CAP_HCSPARAMS1  0x04
#define CAP_HCSPARAMS2  0x08
#define CAP_HCCPARAMS1  0x10
#define CAP_DBOFF       0x14
#define CAP_RTSOFF      0x18
// operational registers
#define OP_USBCMD       0x00
#define OP_USBSTS       0x04
#define OP_PAGESIZE     0x08
#define OP_CRCR         0x18
#define OP_DCBAAP       0x30
#define OP_CONFIG       0x38
#define OP_PORTSC(n)    (0x400 + 0x10 * (n))
// runtime registers (interrupter 0)
#define RT_IMAN         0x20
#define RT_ERSTSZ       0x28
#define RT_ERSTBA       0x30
#define RT_ERDP         0x38

#define CMD_RS          (1u << 0)
#define CMD_HCRST       (1u << 1)
#define STS_HCH         (1u << 0)
#define STS_CNR         (1u << 11)

#define PORTSC_CCS      (1u << 0)
#define PORTSC_PP       (1u << 9)
#define PORTSC_PED      (1u << 1)
#define PORTSC_PR       (1u << 4)
#define PORTSC_PRC      (1u << 21)
#define PORTSC_CHANGES  0x00FE0000u
#define PORTSC_KEEP     ((1u << 9) | (3u << 14) | (1u << 16) | (7u << 25))

#define EVT_CMD_DONE    33
#define EVT_PORT_STATUS 34
#define EVT_TRANSFER    32
#define RING_TRBS       256

#define TRB_SETUP               0x2
#define TRB_DATA                0x3
#define TRB_STATUS              0x4
#define TRB_LINK                0x6
#define TRB_CMD_ENABLE_SLOT     0x9
#define TRB_CMD_ADDRESS_DEVICE  0xB
#define TRB_CMD_EVAL_CONTEXT    0xD
#define TRB_CMD_NOOP            0x17
#define TRB_TC                  (1u << 1)
#define TRB_ISP                 (1u << 2)
#define TRB_IOC                 (1u << 5)
#define TRB_IDT                 (1u << 6)
#define TRB_DIR_IN              (1u << 16)
#define TRB_TYPE(ctl)           (((ctl) >> 10) & 0x3F)


typedef struct {
    uint64_t param;
    uint32_t status;
    uint32_t control;
} XHCI_TRB;

typedef struct {
    uint64_t base;
    uint32_t size;
    uint32_t rsv;
} XHCI_ERSTEntry;

_Static_assert(sizeof(XHCI_TRB) == 16, "TRB must be 16 bytes");
_Static_assert(sizeof(XHCI_ERSTEntry) == 16, "ERST entry must be 16 bytes");

typedef struct {
    bool     done;
    uint32_t code;
    uint32_t residual;
    uint64_t trb;
} XferResult;

typedef struct {
    uint32_t slotId, port, speed;
    void* devCtx;
    void* inCtx;
    volatile XHCI_TRB* ep0Ring;
    uint32_t ep0Enq, ep0Cycle;
    uint32_t ep0Mps;
    uint8_t* ctrlBuf;
    XferResult xfer[32];
    USBBootKeyboard kbd;
    bool hasKbd;
} XHCIDevice;

typedef struct {
    PCIDeviceHeader* pci;
    volatile uint8_t *cap, *op, *rt, *db;
    uint32_t maxSlots, maxPorts, ctxSize;
    bool s64;
    uint64_t* dcbaa;
    volatile XHCI_TRB* cmdRing;
    uint32_t cmdEnq, cmdCycle;
    volatile XHCI_TRB* evRing;
    uint32_t evDeq, evCycle;
    XHCIDevice* devs[256];
    bool     cmdDone;
    uint32_t cmdCode, cmdSlot;
} XHCI;

static XHCI* g_xhci;

static inline uint32_t Rd32(volatile uint8_t* base, uint32_t off) {
    return *(volatile uint32_t*)(base + off);
}
static inline void Wr32(volatile uint8_t* base, uint32_t off, uint32_t v) {
    *(volatile uint32_t*)(base + off) = v;
}
static inline void Wr64(volatile uint8_t* base, uint32_t off, uint64_t v) {
    Wr32(base, off, (uint32_t) v);
    Wr32(base, off + 4, (uint32_t)(v >> 32));
}
static inline void Barrier(void) { asm volatile("" ::: "memory"); }

// The APIC timer is the only tick source after the PIC is disabled.
// Needs interrupts enabled.
static void DelayMs(uint64_t ms) {
    if (APIC_IsEnabled()) APIC_Sleep(ms);
    else                  PIT_Sleep(ms);
}

// Waits up to timeoutMs for (reg & mask) == want.
static bool WaitReg(volatile uint8_t* base, uint32_t off, uint32_t mask, uint32_t want, uint32_t timeoutMs) {
    for (uint32_t i = 0; i < timeoutMs; i++) {
        if ((Rd32(base, off) & mask) == want) return true;
        DelayMs(1);
    }
    return (Rd32(base, off) & mask) == want;
}

// Pops the next event TRB (if its cycle bit matches) and advances ERDP.
static bool NextEvent(XHCI* x, XHCI_TRB* out, uint32_t timeoutMs) {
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
static void HandleEvent(XHCI* x, const XHCI_TRB* ev) {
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
        XferResult* r = &d->xfer[dci];
        r->trb      = ev->param;
        r->code     = ev->status >> 24;
        r->residual = ev->status & 0xFFFFFF;
        r->done     = true;
        break;
    }
    case EVT_PORT_STATUS:
        break;
    default:
        break;
    }
}

// Drains every pending event through HandleEvent.
static void PumpEvents(XHCI* x) {
    XHCI_TRB ev;
    while (NextEvent(x, &ev, 0)) HandleEvent(x, &ev);
}

// Allocates zeroed, page-aligned, physically contiguous DMA memory
// (RAM is identity-mapped, so the pointer is also the physical address).
static void* DmaAlloc(uint64_t pages, bool s64) {
    void* p = PFA_RequestContiguous(pages, s64 ? 0 : 0x100000000ULL);
    if (p) MEM_Set(p, 0, pages * MEM_FRAME_SIZE);
    return p;
}

// Waits for the next Command Completion Event. Hotplug events are skipped.
static bool CmdWait(XHCI* x, uint32_t* code, uint32_t* slot) {
    for (uint32_t i = 0; i < 2000; i++) {
        PumpEvents(x);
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
static bool XferWait(XHCI* x, XferResult* r, uint64_t finalTrb, uint32_t timeoutMs) {
    for (uint32_t i = 0; i < timeoutMs; i++) {
        PumpEvents(x);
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
static volatile XHCI_TRB* RingPush(volatile XHCI_TRB* ring, uint32_t* enq, uint32_t* cycle,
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
static void CmdSubmit(XHCI* x, uint64_t param, uint32_t status, uint32_t control) {
    RingPush(x->cmdRing, &x->cmdEnq, &x->cmdCycle, param, status, control);
    Barrier();
    Wr32(x->db, 0, 0);
}

// Returns a pointer to the dwords of context entry `index` (entries are
// ctxSize bytes: 32 or 64, depending on HCCPARAMS1.CSZ).
static volatile uint32_t* Ctx(XHCI* x, void* base, uint32_t index) {
    return (volatile uint32_t*)((uint8_t*) base + (uint64_t) index * x->ctxSize);
}

// Runs one control transfer on EP0. buf must be DMA memory.
static bool ControlTransfer(XHCI* x, XHCIDevice* d, const USBSetupPacket* setup, void* buf) {
    bool hasData = setup->wLength != 0;
    bool in      = (setup->bmRequestType & 0x80) != 0;

    uint64_t setupParam;
    MEM_Copy(&setupParam, setup, 8);

    XferResult* r = &d->xfer[1];
    r->done = false;

    // transfer type: none / OUT / IN
    uint32_t trt = !hasData ? 0 : (in ? 3 : 2);
    RingPush(d->ep0Ring, &d->ep0Enq, &d->ep0Cycle, setupParam, 8,
             (TRB_SETUP << 10) | TRB_IDT | (trt << 16));

    if (hasData) {
        RingPush(d->ep0Ring, &d->ep0Enq, &d->ep0Cycle, (uint64_t) buf, setup->wLength,
                 (TRB_DATA << 10) | TRB_ISP | (in ? TRB_DIR_IN : 0));
    }

    volatile XHCI_TRB* status = RingPush(d->ep0Ring, &d->ep0Enq, &d->ep0Cycle, 0, 0,
             (TRB_STATUS << 10) | TRB_IOC | ((hasData && in) ? 0 : TRB_DIR_IN));

    Barrier();
    Wr32(x->db, 4 * d->slotId, 1);
    return XferWait(x, r, (uint64_t) status, 1000);
}

static bool GetDescriptor(XHCI* x, XHCIDevice* d, uint8_t type, uint8_t index,
                          uint16_t len, void* buf) {
    USBSetupPacket p = {
        .bmRequestType = 0x80,
        .bRequest      = USB_REQ_GET_DESCRIPTOR,
        .wValue        = (uint16_t)((type << 8) | index),
        .wIndex        = 0,
        .wLength       = len,
    };
    return ControlTransfer(x, d, &p, buf);
}

static bool SendRequest(XHCI* x, XHCIDevice* d, uint8_t reqType, uint8_t req,
                        uint16_t value, uint16_t index) {
    USBSetupPacket p = {
        .bmRequestType = reqType,
        .bRequest      = req,
        .wValue        = value,
        .wIndex        = index,
        .wLength       = 0,
    };
    return ControlTransfer(x, d, &p, NULL);
}

// Resets a port and waits until it is enabled. PORTSC mixes RW1C bits
// (PED, change bits) with plain RW bits, so every write goes through
// PORTSC_KEEP.
static bool PortReset(XHCI* x, uint32_t port) {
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

// Asks the controller for a device slot. Returns the slot ID, or 0 on failure.
static uint32_t EnableSlot(XHCI* x) {
    uint32_t code, slot;
    CmdSubmit(x, 0, 0, TRB_CMD_ENABLE_SLOT << 10);
    if (!CmdWait(x, &code, &slot)) { print("xHCI: Enable Slot timed out\n"); return 0; }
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
    volatile uint32_t* icc  = Ctx(x, d->inCtx, 0);
    volatile uint32_t* inEp = Ctx(x, d->inCtx, 2);
    volatile uint32_t* outEp = Ctx(x, d->devCtx, 1);

    icc[1] = 1u << 1;
    for (uint32_t i = 0; i < x->ctxSize / 4; i++) inEp[i] = outEp[i];
    inEp[1] = (inEp[1] & 0xFFFFu) | (mps << 16);

    uint32_t code, slot;
    CmdSubmit(x, (uint64_t) d->inCtx, 0, (TRB_CMD_EVAL_CONTEXT << 10) | (d->slotId << 24));
    if (!CmdWait(x, &code, &slot) || code != 1) {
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

    if (!GetDescriptor(x, d, USB_DESC_DEVICE, 0, 8, dd)) return false;

    uint32_t mps = d->speed >= 4 ? (1u << dd->bMaxPacketSize0) : dd->bMaxPacketSize0;
    if (mps != d->ep0Mps && !EvaluateEp0(x, d, mps)) return false;

    if (!GetDescriptor(x, d, USB_DESC_DEVICE, 0, sizeof(USBDeviceDescriptor), dd)) return false;

    print("USB device: VID %X PID %X, class %u, bcdUSB %X, ep0 mps %u, %u config(s)\n",
          dd->idVendor, dd->idProduct, dd->bDeviceClass, dd->bcdUSB,
          d->ep0Mps, dd->bNumConfigurations);
    return true;
}

// Reads the full configuration descriptor, locates a HID boot keyboard and
// puts both the device and the keyboard interface into the state we want.
static bool SetupKeyboard(XHCI* x, XHCIDevice* d) {
    uint8_t* buf = d->ctrlBuf;

    // 9 bytes first to learn wTotalLength, then the whole thing
    if (!GetDescriptor(x, d, USB_DESC_CONFIG, 0, sizeof(USBConfigDescriptor), buf)) return false;
    uint16_t total = ((USBConfigDescriptor*) buf)->wTotalLength;
    if (total < sizeof(USBConfigDescriptor) || total > MEM_FRAME_SIZE) {
        print("USB: bad config descriptor length %u\n", total);
        return false;
    }
    if (!GetDescriptor(x, d, USB_DESC_CONFIG, 0, total, buf)) return false;

    USBBootKeyboard kbd;
    if (!USB_FindBootKeyboard(buf, total, &kbd)) {
        print("USB: no HID boot keyboard on this device\n");
        return false;
    }
    print("USB: HID boot keyboard: config %u, interface %u, ep %X, mps %u, interval %u\n",
          kbd.configValue, kbd.interfaceNumber, kbd.epAddress, kbd.epMaxPacket, kbd.epInterval);

    if (!SendRequest(x, d, 0x00, USB_REQ_SET_CONFIGURATION, kbd.configValue, 0)) return false;
    if (!SendRequest(x, d, 0x21, HID_REQ_SET_PROTOCOL, 0, kbd.interfaceNumber)) return false;   // 0 = boot
    if (!SendRequest(x, d, 0x21, HID_REQ_SET_IDLE, 0, kbd.interfaceNumber))
        print("USB: SET_IDLE rejected (allowed by the spec, ignoring)\n");

    d->kbd    = kbd;
    d->hasKbd = true;
    print("USB: keyboard configured (boot protocol)\n");
    return true;
}

// Builds the device/input contexts and EP0 transfer ring for a slot, then
// issues Address Device (the controller sends SET_ADDRESS for us).
static bool AddressDevice(XHCI* x, uint32_t slotId, uint32_t port, uint32_t speed) {
    XHCIDevice* dev = MEM_Malloc(sizeof(XHCIDevice));
    if (!dev) return false;
    MEM_Set(dev, 0, sizeof(XHCIDevice));
    dev->slotId  = slotId;
    dev->port    = port;
    dev->speed   = speed;
    dev->devCtx  = DmaAlloc(1, x->s64);
    dev->inCtx   = DmaAlloc(1, x->s64);
    dev->ep0Ring = DmaAlloc(1, x->s64);
    dev->ctrlBuf = DmaAlloc(1, x->s64);
    dev->ep0Mps  = DefaultEp0Mps(speed);
    if (!dev->devCtx || !dev->inCtx || !dev->ep0Ring || !dev->ctrlBuf) return false;

    // EP0 transfer ring: 255 TRBs + link TRB back to the start
    dev->ep0Cycle = 1;
    dev->ep0Ring[RING_TRBS - 1].param   = (uint64_t) dev->ep0Ring;
    dev->ep0Ring[RING_TRBS - 1].control = (TRB_LINK << 10) | TRB_TC;

    // Input control context: add slot context (A0) and EP0 context (A1)
    volatile uint32_t* icc = Ctx(x, dev->inCtx, 0);
    icc[0] = 0;
    icc[1] = (1u << 0) | (1u << 1);

    // Slot context: speed, one valid endpoint context, root hub port (1-based)
    volatile uint32_t* slot = Ctx(x, dev->inCtx, 1);
    slot[0] = (speed << 20) | (1u << 27);
    slot[1] = (port + 1) << 16;

    // EP0 context (DCI 1): control endpoint, CErr 3, ring pointer + dequeue cycle state
    volatile uint32_t* ep0 = Ctx(x, dev->inCtx, 2);
    ep0[1] = (3u << 1) | (4u << 3) | (dev->ep0Mps << 16);
    ep0[2] = (uint32_t)(uint64_t) dev->ep0Ring | 1;
    ep0[3] = (uint32_t)((uint64_t) dev->ep0Ring >> 32);
    ep0[4] = 8;

    x->dcbaa[slotId] = (uint64_t) dev->devCtx;
    x->devs[slotId]  = dev;

    uint32_t code, evSlot;
    CmdSubmit(x, (uint64_t) dev->inCtx, 0, (TRB_CMD_ADDRESS_DEVICE << 10) | (slotId << 24));
    if (!CmdWait(x, &code, &evSlot)) { print("xHCI: Address Device timed out\n"); return false; }
    if (code != 1) { print("xHCI: Address Device failed, code %u\n", code); return false; }

    DelayMs(5);

    volatile uint32_t* outSlot = Ctx(x, dev->devCtx, 0);
    volatile uint32_t* outEp0  = Ctx(x, dev->devCtx, 1);
    print("xHCI: slot %u addressed: usb addr %u, slot state %u, ep0 state %u\n",
          slotId, outSlot[3] & 0xFF, outSlot[3] >> 27, outEp0[0] & 7);
    return true;
}

// Brings one connected port from "device present" to "addressed device".
static void EnumeratePort(XHCI* x, uint32_t port) {
    uint32_t sc = Rd32(x->op, OP_PORTSC(port));
    if (!(sc & PORTSC_CCS)) return;

    // USB3 ports come up enabled after link training; USB2 ports need a reset.
    if (!(sc & PORTSC_PED) && !PortReset(x, port)) {
        print("xHCI: port %u reset failed\n", port + 1);
        return;
    }

    sc = Rd32(x->op, OP_PORTSC(port));
    uint32_t speed = (sc >> 10) & 0xF;
    print("xHCI: port %u enabled, speed id %u\n", port + 1, speed);

    PumpEvents(x);

    uint32_t slot = EnableSlot(x);
    if (slot == 0) return;
    if (!AddressDevice(x, slot, port, speed)) return;
    if (IdentifyDevice(x, x->devs[slot])) (void) SetupKeyboard(x, x->devs[slot]);
}

// Maps the controller, resets it, builds the DCBAA, command ring and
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
    x->dcbaa = DmaAlloc(1, x->s64);
    if (!x->dcbaa) return false;
    uint32_t spb = (((hcs2 >> 21) & 0x1F) << 5) | ((hcs2 >> 27) & 0x1F);
    if (spb) {
        uint64_t* arr = DmaAlloc(1, x->s64);
        if (!arr) return false;
        for (uint32_t i = 0; i < spb; i++) {
            void* page = DmaAlloc(1, x->s64);
            if (!page) return false;
            arr[i] = (uint64_t) page;
        }
        x->dcbaa[0] = (uint64_t) arr;
    }
    Wr64(x->op, OP_DCBAAP, (uint64_t) x->dcbaa);

    // Command ring: 255 TRBs + a link TRB back to the start
    x->cmdRing = DmaAlloc(1, x->s64);
    if (!x->cmdRing) return false;
    x->cmdCycle = 1;
    x->cmdRing[RING_TRBS - 1].param   = (uint64_t) x->cmdRing;
    x->cmdRing[RING_TRBS - 1].control = (TRB_LINK << 10) | TRB_TC;
    Wr64(x->op, OP_CRCR, (uint64_t) x->cmdRing | 1);

    // Event ring: one segment of 256 TRBs
    x->evRing = DmaAlloc(1, x->s64);
    XHCI_ERSTEntry* erst = DmaAlloc(1, x->s64);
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

    CmdSubmit(x, 0, 0, TRB_CMD_NOOP << 10);
    uint32_t code, slot;
    if (!CmdWait(x, &code, &slot)) { print("xHCI: NOOP timed out\n"); return false; }
    print("xHCI: NOOP completion code %u\n", code);

    DelayMs(50);
    for (uint32_t i = 0; i < x->maxPorts; i++) {
        uint32_t sc = Rd32(x->op, OP_PORTSC(i));
        if (!(sc & PORTSC_PP)) {
            Wr32(x->op, OP_PORTSC(i), (sc & PORTSC_KEEP) | PORTSC_PP);
            continue;
        }
        if (sc & PORTSC_CCS) EnumeratePort(x, i);
    }

    g_xhci = x;
    print("xHCI: %u slots, %u ports\n", x->maxSlots, x->maxPorts);
    return true;
}
