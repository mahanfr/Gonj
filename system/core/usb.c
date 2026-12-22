#include "../gonj_ipc.h"
#include "../lib/proto/term.h"
#include <stdbool.h>
#include <stdint.h>

// xHCI + USB hub + HID boot keyboard driver (polling). Ported from the kernel's xhci.c / hub.c /
// keyboard.c. Handles: 0 PCI config space, 1 controller registers, 2 DMA memory, 3 send side of
// the terminal endpoint. arg = size of the register BAR.
#define H_CFG  0
#define H_BAR  1
#define H_DMA  2
#define H_TERM 3

// ---------------------------------------------------------------- USB definitions
#define USB_DESC_DEVICE 0x01
#define USB_DESC_CONFIG 0x02
#define USB_DESC_INTERFACE 0x04
#define USB_DESC_ENDPOINT 0x05
#define USB_DESC_HUB 0x29
#define USB_REQ_GET_STATUS 0x00
#define USB_REQ_CLEAR_FEATURE 0x01
#define USB_REQ_SET_FEATURE 0x03
#define USB_REQ_GET_DESCRIPTOR 0x06
#define USB_REQ_SET_CONFIGURATION 0x09
#define USB_CLASS_HID 0x03
#define USB_CLASS_HUB 0x09
#define USB_ANY 0xFF
#define HID_SUBCLASS_BOOT 0x01
#define HID_PROTOCOL_KEYBOARD 0x01
#define HID_REQ_SET_IDLE 0x0A
#define HID_REQ_SET_PROTOCOL 0x0B
#define HUB_PC_CONNECTION 0x01
#define HUB_PC_RESET 0x10
#define HUB_FEAT_PORT_RESET 0x04
#define HUB_FEAT_PORT_POWER 0x08
#define HUB_PS_CONNECTION 0x01
#define HUB_PS_ENABLE 0x02
#define HUB_PS_LOW_SPEED 0x200
#define HUB_PS_HIGH_SPEED 0x400
#define HUB_FEAT_C_PORT_BASE 16

typedef struct { uint8_t bmRequestType, bRequest; uint16_t wValue, wIndex, wLength; } __attribute__((packed)) SetupPacket;
typedef struct { uint8_t bLength, bDescriptorType; uint16_t wTotalLength; uint8_t bNumInterfaces, bConfigurationValue, iConfiguration, bmAttributes, bMaxPower; } __attribute__((packed)) ConfigDesc;
typedef struct { uint8_t bLength, bDescriptorType, bInterfaceNumber, bAlternateSetting, bNumEndpoints, bInterfaceClass, bInterfaceSubClass, bInterfaceProtocol, iInterface; } __attribute__((packed)) InterfaceDesc;
typedef struct { uint8_t bLength, bDescriptorType; uint16_t bcdUSB; uint8_t bDeviceClass, bDeviceSubClass, bDeviceProtocol, bMaxPacketSize0; uint16_t idVendor, idProduct, bcdDevice; uint8_t iManufacturer, iProduct, iSerialNumber, bNumConfigurations; } __attribute__((packed)) DeviceDesc;
typedef struct { uint8_t bLength, bDescriptorType, bEndpointAddress, bmAttributes; uint16_t wMaxPacketSize; uint8_t bInterval; } __attribute__((packed)) EndpointDesc;
_Static_assert(sizeof(SetupPacket) == 8 && sizeof(DeviceDesc) == 18 && sizeof(ConfigDesc) == 9 &&
               sizeof(InterfaceDesc) == 9 && sizeof(EndpointDesc) == 7, "descriptor sizes");

typedef struct { uint8_t configValue, interfaceNumber, epAddress; uint16_t epMaxPacket; uint8_t epInterval; } IntrEp;

// First interrupt IN endpoint of the first interface matching class/subclass/protocol.
static bool FindIntrEp(const uint8_t* cfg, uint32_t len, uint8_t cls, uint8_t sub, uint8_t proto, IntrEp* out) {
    if (len < sizeof(ConfigDesc)) return false;
    const ConfigDesc* c = (const ConfigDesc*) cfg;
    if (c->bDescriptorType != USB_DESC_CONFIG || c->bLength < sizeof(ConfigDesc)) return false;
    uint32_t total = c->wTotalLength < len ? c->wTotalLength : len;
    bool match = false;
    uint32_t off = c->bLength;
    while (off + 2 <= total) {
        uint8_t dlen = cfg[off], dtype = cfg[off + 1];
        if (dlen < 2 || off + dlen > total) break;
        if (dtype == USB_DESC_INTERFACE && dlen >= sizeof(InterfaceDesc)) {
            const InterfaceDesc* i = (const InterfaceDesc*)(cfg + off);
            match = i->bAlternateSetting == 0 && i->bInterfaceClass == cls &&
                    (sub == USB_ANY || i->bInterfaceSubClass == sub) &&
                    (proto == USB_ANY || i->bInterfaceProtocol == proto);
            if (match) { out->configValue = c->bConfigurationValue; out->interfaceNumber = i->bInterfaceNumber; }
        } else if (dtype == USB_DESC_ENDPOINT && dlen >= sizeof(EndpointDesc) && match) {
            const EndpointDesc* e = (const EndpointDesc*)(cfg + off);
            if ((e->bmAttributes & 3) == 3 && (e->bEndpointAddress & 0x80)) {
                out->epAddress = e->bEndpointAddress;
                out->epMaxPacket = e->wMaxPacketSize & 0x7FF;
                out->epInterval = e->bInterval;
                return true;
            }
        }
        off += dlen;
    }
    return false;
}

// ---------------------------------------------------------------- xHCI definitions
#define CAP_CAPLENGTH 0x00
#define CAP_HCSPARAMS1 0x04
#define CAP_HCSPARAMS2 0x08
#define CAP_HCCPARAMS1 0x10
#define CAP_DBOFF 0x14
#define CAP_RTSOFF 0x18
#define OP_USBCMD 0x00
#define OP_USBSTS 0x04
#define OP_PAGESIZE 0x08
#define OP_CRCR 0x18
#define OP_DCBAAP 0x30
#define OP_CONFIG 0x38
#define OP_PORTSC(n) (0x400 + 0x10 * (n))
#define RT_ERSTSZ 0x28
#define RT_ERSTBA 0x30
#define RT_ERDP 0x38
#define CMD_RS (1u << 0)
#define CMD_HCRST (1u << 1)
#define STS_HCH (1u << 0)
#define STS_CNR (1u << 11)
#define PORTSC_CCS (1u << 0)
#define PORTSC_PP (1u << 9)
#define PORTSC_PED (1u << 1)
#define PORTSC_PR (1u << 4)
#define PORTSC_CSC (1u << 17)
#define PORTSC_PRC (1u << 21)
#define PORTSC_CHANGES 0x00FE0000u
#define PORTSC_KEEP 0x0E01C200u
#define EVT_TRANSFER 0x20
#define EVT_CMD_DONE 0x21
#define EVT_PORT_STATUS 0x22
#define RING_TRBS 0x100
#define TRB_NORMAL 0x01
#define TRB_SETUP 0x02
#define TRB_DATA 0x03
#define TRB_STATUS 0x04
#define TRB_LINK 0x06
#define TRB_CMD_ENABLE_SLOT 0x09
#define TRB_CMD_DISABLE_SLOT 0x0A
#define TRB_CMD_ADDRESS_DEVICE 0x0B
#define TRB_CMD_CONF_ENDPOINT 0x0C
#define TRB_CMD_EVAL_CONTEXT 0x0D
#define TRB_CMD_RESET_ENDPOINT 0x0E
#define TRB_CMD_SET_TR_DEQUEUE 0x10
#define TRB_CMD_NOOP 0x17
#define TRB_TC (1u << 1)
#define TRB_ISP (1u << 2)
#define TRB_IOC (1u << 5)
#define TRB_IDT (1u << 6)
#define TRB_DIR_IN (1u << 16)
#define TRB_TYPE(ctl) (((ctl) >> 10) & 0x3F)

typedef struct { uint64_t param; uint32_t status; uint32_t control; } TRB;
typedef struct { uint64_t base; uint32_t size, rsv; } ERSTEntry;
typedef struct { bool done; uint32_t code, residual; uint64_t trb; } XferResult;
_Static_assert(sizeof(TRB) == 16 && sizeof(ERSTEntry) == 16, "ring structures");

typedef struct Dev {
    uint32_t slotId, port, speed;
    uint32_t parentSlot, parentPort, depth, routeString, ttSlot, ttPort;
    uint8_t  devClass;
    void* devCtx;
    void* inCtx;
    volatile TRB* ep0Ring;
    uint32_t ep0Enq, ep0Cycle, ep0Mps;
    uint8_t* ctrlBuf;
    XferResult xfer[32];
    IntrEp kbd;
    bool hasKbd, noKbd;
    volatile TRB* kbdRing;
    uint32_t kbdEnq, kbdCycle, kbdDci;
    uint8_t* kbdBuf;
    bool kbdActive, kbdRecover;
    uint32_t kbdLastCode, kbdFailures;
    bool isHub;
    uint32_t hubPorts, hubMask, hubPending, hubDci, hubLen;
    uint8_t childSlot[16];
    volatile TRB* hubRing;
    uint32_t hubEnq, hubCycle;
    uint8_t* hubBuf;
    bool hubActive, hubRecover;
} Dev;

typedef struct {
    volatile uint8_t *cap, *op, *rt, *db;
    uint32_t maxSlots, maxPorts, ctxSize;
    bool s64;
    uint64_t* dcbaa;
    volatile TRB* cmdRing;
    uint32_t cmdEnq, cmdCycle;
    volatile TRB* evRing;
    uint32_t evDeq, evCycle;
    Dev* devs[256];
    bool cmdDone;
    uint32_t cmdCode, cmdSlot;
    bool portPending[256], portForceReset[256];
    bool servicing;
} Xhci;

static Xhci X;
static bool g_ready;

// ---------------------------------------------------------------- DMA memory and registers
// One DMA block from the kernel, handed out page by page. Everything the controller reads
// or writes lives in it, so a physical address is "block physical base + offset".
#define POOL_PAGES 200
static uint8_t* g_pool;
static uint64_t g_poolPhys;
static uint8_t  g_used[POOL_PAGES];

static void* DmaPage(void) {
    for (uint32_t i = 0; i < POOL_PAGES; i++) {
        if (g_used[i]) continue;
        g_used[i] = 1;
        uint8_t* p = g_pool + (uint64_t) i * 4096;
        memset(p, 0, 4096);
        return p;
    }
    return NULL;
}

static void DmaFree(volatile void* p) {
    if (!p) return;
    uint64_t i = (uint64_t)((volatile uint8_t*) p - g_pool) / 4096;
    if (i < POOL_PAGES) g_used[i] = 0;
}

static uint64_t Phys(const volatile void* p) { return g_poolPhys + (uint64_t)((const volatile uint8_t*) p - g_pool); }

static uint32_t Rd32(volatile uint8_t* base, uint32_t off) { return *(volatile uint32_t*)(base + off); }
static void Wr32(volatile uint8_t* base, uint32_t off, uint32_t v) { *(volatile uint32_t*)(base + off) = v; }
static void Wr64(volatile uint8_t* base, uint32_t off, uint64_t v) { Wr32(base, off, (uint32_t) v); Wr32(base, off + 4, (uint32_t)(v >> 32)); }
static void Barrier(void) { asm volatile("" ::: "memory"); }
static void DelayMs(uint64_t ms) { gonj_sleep(ms); }

static bool WaitReg(volatile uint8_t* base, uint32_t off, uint32_t mask, uint32_t want, uint32_t timeoutMs) {
    for (uint32_t i = 0; i < timeoutMs; i++) {
        if ((Rd32(base, off) & mask) == want) return true;
        DelayMs(1);
    }
    return (Rd32(base, off) & mask) == want;
}

static volatile uint32_t* Ctx(Xhci* x, void* base, uint32_t index) {
    return (volatile uint32_t*)((uint8_t*) base + (uint64_t) index * x->ctxSize);
}

// ---------------------------------------------------------------- HID keyboard
#define MOD_SHIFT 0x22
#define USAGE_ROLLOVER 0x01
#define USAGE_CAPSLOCK 0x39
#define REPEAT_DELAY_MS 500
#define REPEAT_RATE_MS 33

static const char kNormal[]  = "\0\0\0\0abcdefghijklmnopqrstuvwxyz1234567890\n\0\b\t -=[]\\#;'`,./";
static const char kShifted[] = "\0\0\0\0ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()\n\0\b\t _+{}|~:\"~<>?";
static const char kKeypad[]  = "/*-+\n1234567890.";
_Static_assert(sizeof(kNormal) - 1 == 0x39 && sizeof(kShifted) - 1 == 0x39 && sizeof(kKeypad) - 1 == 16, "key tables");

static uint8_t g_prevKeys[6], g_mods, g_repeatUsage;
static bool g_caps;
static uint64_t g_nextRepeat;

static void SendKey(uint8_t mods, char c) {
    gonj_msg m = { .label = TERM_KEY, .data = { (uint64_t) mods | ((uint64_t)(uint8_t) c << 8) }, .handle = HANDLE_NONE };
    gonj_send(H_TERM, &m);              // fails quietly while the terminal is not there
}

static char Translate(uint8_t usage, bool shift, bool caps) {
    if (usage >= 0x04 && usage <= 0x1D) return ((shift != caps) ? kShifted : kNormal)[usage];
    if (usage < sizeof(kNormal) - 1)    return (shift ? kShifted : kNormal)[usage];
    if (usage >= 0x54 && usage <= 0x63) return kKeypad[usage - 0x54];
    return 0;
}

static bool InList(const uint8_t* list, uint8_t usage) {
    for (int i = 0; i < 6; i++) if (list[i] == usage) return true;
    return false;
}

static void KeyboardReset(void) { memset(g_prevKeys, 0, sizeof(g_prevKeys)); g_mods = 0; g_repeatUsage = 0; }

// Boot report: [modifiers, reserved, key1..key6]. New keys are presses, missing keys releases.
static void Report(const uint8_t r[8]) {
    const uint8_t* keys = r + 2;
    if (keys[0] == USAGE_ROLLOVER) return;
    g_mods = r[0];
    bool shift = (g_mods & MOD_SHIFT) != 0;
    for (int i = 0; i < 6; i++) {
        uint8_t u = keys[i];
        if (u == 0 || InList(g_prevKeys, u)) continue;
        char c = 0;
        if (u == USAGE_CAPSLOCK) g_caps = !g_caps;
        else                     c = Translate(u, shift, g_caps);
        if (c) {
            SendKey(g_mods, c);
            g_repeatUsage = u;
            g_nextRepeat = gonj_uptime() + REPEAT_DELAY_MS;
        }
    }
    if (g_repeatUsage && !InList(keys, g_repeatUsage)) g_repeatUsage = 0;
    memcpy(g_prevKeys, keys, 6);
}

// USB keyboards only report changes, so a held key is repeated by the host.
static void KeyboardTick(void) {
    if (!g_repeatUsage) return;
    uint64_t now = gonj_uptime();
    if (now < g_nextRepeat) return;
    char c = Translate(g_repeatUsage, (g_mods & MOD_SHIFT) != 0, g_caps);
    if (c) SendKey(g_mods, c);
    g_nextRepeat = now + REPEAT_RATE_MS;
}

// ---------------------------------------------------------------- rings and commands
static void CmdSubmit(Xhci* x, uint64_t param, uint32_t status, uint32_t control);
static volatile TRB* RingPush(volatile TRB* ring, uint32_t* enq, uint32_t* cycle, uint64_t param, uint32_t status, uint32_t control) {
    volatile TRB* t = &ring[*enq];
    t->param = param;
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

static void CmdSubmit(Xhci* x, uint64_t param, uint32_t status, uint32_t control) {
    RingPush(x->cmdRing, &x->cmdEnq, &x->cmdCycle, param, status, control);
    Barrier();
    Wr32(x->db, 0, 0);
}

static void KeyboardEvent(Xhci* x, Dev* d, uint32_t code);
static void HubEvent(Xhci* x, Dev* d, uint32_t code);

static bool NextEvent(Xhci* x, TRB* out, uint32_t timeoutMs) {
    for (uint32_t i = 0;; i++) {
        volatile TRB* t = &x->evRing[x->evDeq];
        uint32_t ctl = t->control;
        if ((ctl & 1) == x->evCycle) {
            Barrier();
            out->param = t->param; out->status = t->status; out->control = ctl;
            if (++x->evDeq == RING_TRBS) { x->evDeq = 0; x->evCycle ^= 1; }
            Wr64(x->rt, RT_ERDP, Phys(&x->evRing[x->evDeq]) | (1u << 3));
            return true;
        }
        if (i >= timeoutMs) return false;
        DelayMs(1);
    }
}

static void HandleEvent(Xhci* x, const TRB* ev) {
    switch (TRB_TYPE(ev->control)) {
    case EVT_CMD_DONE:
        x->cmdCode = ev->status >> 24;
        x->cmdSlot = ev->control >> 24;
        x->cmdDone = true;
        break;
    case EVT_TRANSFER: {
        uint32_t slot = ev->control >> 24, dci = (ev->control >> 16) & 0x1F;
        Dev* d = x->devs[slot];
        if (!d) break;
        if (d->kbdActive && dci == d->kbdDci) { KeyboardEvent(x, d, ev->status >> 24); break; }
        if (d->hubActive && dci == d->hubDci) { HubEvent(x, d, ev->status >> 24); break; }
        XferResult* r = &d->xfer[dci];
        r->trb = ev->param;
        r->code = ev->status >> 24;
        r->residual = ev->status & 0xFFFFFF;
        r->done = true;
        break;
    }
    case EVT_PORT_STATUS: {
        uint32_t port = (uint32_t)((ev->param >> 24) & 0xFF);
        if (port >= 1 && port <= x->maxPorts) x->portPending[port - 1] = true;
        break;
    }
    default: break;
    }
}

static void PumpEvents(Xhci* x) {
    TRB ev;
    while (NextEvent(x, &ev, 0)) HandleEvent(x, &ev);
}

static bool CmdWait(Xhci* x, uint32_t* code, uint32_t* slot) {
    for (uint32_t i = 0; i < 2000; i++) {
        PumpEvents(x);
        if (x->cmdDone) { x->cmdDone = false; *code = x->cmdCode; *slot = x->cmdSlot; return true; }
        DelayMs(1);
    }
    return false;
}

static bool XferWait(Xhci* x, XferResult* r, uint64_t finalTrb, uint32_t timeoutMs) {
    for (uint32_t i = 0; i < timeoutMs; i++) {
        PumpEvents(x);
        if (r->done) {
            r->done = false;
            if (r->code != 1 && r->code != 13) { gonj_logf("usb: transfer error, code %u", r->code); return false; }
            if (r->trb == finalTrb) return true;
        }
        DelayMs(1);
    }
    gonj_log("usb: transfer timed out");
    return false;
}

static uint32_t EpInterval(uint32_t speed, uint32_t bInterval) {
    if (bInterval == 0) bInterval = 1;
    if (speed >= 3) { if (bInterval > 16) bInterval = 16; return bInterval - 1; }
    uint32_t uframes = bInterval * 8;
    uint32_t e = 31 - (uint32_t) __builtin_clz(uframes);
    if (e < 3) e = 3;
    if (e > 10) e = 10;
    return e;
}

static bool ControlTransfer(Xhci* x, Dev* d, const SetupPacket* setup, void* buf) {
    bool hasData = setup->wLength != 0;
    bool in = (setup->bmRequestType & 0x80) != 0;
    uint64_t setupParam;
    memcpy(&setupParam, setup, 8);

    XferResult* r = &d->xfer[1];
    r->done = false;
    uint32_t trt = !hasData ? 0 : (in ? 3 : 2);
    RingPush(d->ep0Ring, &d->ep0Enq, &d->ep0Cycle, setupParam, 8, (TRB_SETUP << 10) | TRB_IDT | (trt << 16));
    if (hasData)
        RingPush(d->ep0Ring, &d->ep0Enq, &d->ep0Cycle, Phys(buf), setup->wLength, (TRB_DATA << 10) | TRB_ISP | (in ? TRB_DIR_IN : 0));
    volatile TRB* status = RingPush(d->ep0Ring, &d->ep0Enq, &d->ep0Cycle, 0, 0,
                                    (TRB_STATUS << 10) | TRB_IOC | ((hasData && in) ? 0 : TRB_DIR_IN));
    Barrier();
    Wr32(x->db, 4 * d->slotId, 1);
    return XferWait(x, r, Phys(status), 1000);
}

static bool GetDescriptor(Xhci* x, Dev* d, uint8_t type, uint8_t index, uint16_t len, void* buf) {
    SetupPacket p = { .bmRequestType = 0x80, .bRequest = USB_REQ_GET_DESCRIPTOR,
                      .wValue = (uint16_t)((type << 8) | index), .wIndex = 0, .wLength = len };
    return ControlTransfer(x, d, &p, buf);
}

static bool SendRequest(Xhci* x, Dev* d, uint8_t reqType, uint8_t req, uint16_t value, uint16_t index) {
    SetupPacket p = { .bmRequestType = reqType, .bRequest = req, .wValue = value, .wIndex = index, .wLength = 0 };
    return ControlTransfer(x, d, &p, NULL);
}

static bool DisableSlot(Xhci* x, uint32_t slotId) {
    uint32_t code = 0, slot = 0;
    CmdSubmit(x, 0, 0, (TRB_CMD_DISABLE_SLOT << 10) | (slotId << 24));
    if (!CmdWait(x, &code, &slot)) return false;
    return code == 1 || code == 11;
}

static bool PortReset(Xhci* x, uint32_t port) {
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

static void TeardownDevice(Xhci* x, Dev* d) {
    uint32_t slotId = d->slotId;
    d->kbdActive = d->kbdRecover = d->hubActive = d->hubRecover = false;
    for (uint32_t i = 0; i < 16; i++) {
        uint32_t child = d->childSlot[i];
        if (child && x->devs[child]) TeardownDevice(x, x->devs[child]);
    }
    if (d->parentSlot && x->devs[d->parentSlot] && d->parentPort >= 1 && d->parentPort <= 16)
        x->devs[d->parentSlot]->childSlot[d->parentPort - 1] = 0;

    bool ok = DisableSlot(x, slotId);
    x->dcbaa[slotId] = 0;
    x->devs[slotId] = NULL;
    if (d->hasKbd) KeyboardReset();
    if (!ok) { gonj_logf("usb: Disable Slot %u failed, leaking its memory", slotId); return; }
    DmaFree(d->devCtx); DmaFree(d->inCtx); DmaFree(d->ep0Ring); DmaFree(d->ctrlBuf);
    DmaFree(d->kbdRing); DmaFree(d->kbdBuf); DmaFree(d->hubRing); DmaFree(d->hubBuf);
    free(d);
    gonj_logf("usb: slot %u released", slotId);
}

static Dev* DeviceOnPort(Xhci* x, uint32_t port) {
    for (uint32_t s = 1; s <= x->maxSlots; s++)
        if (x->devs[s] && x->devs[s]->port == port && x->devs[s]->parentSlot == 0) return x->devs[s];
    return NULL;
}

static uint32_t EnableSlot(Xhci* x) {
    uint32_t code = 0, slot = 0;
    CmdSubmit(x, 0, 0, TRB_CMD_ENABLE_SLOT << 10);
    if (!CmdWait(x, &code, &slot)) { gonj_log("usb: Enable Slot timed out"); return 0; }
    if (code != 1) { gonj_logf("usb: Enable Slot failed, code %u", code); return 0; }
    return slot;
}

static uint32_t DefaultEp0Mps(uint32_t speed) {
    switch (speed) { case 2: return 8; case 1: return 64; case 3: return 64; default: return 512; }
}

static bool EvaluateEp0(Xhci* x, Dev* d, uint32_t mps) {
    memset(d->inCtx, 0, 4096);
    volatile uint32_t* icc = Ctx(x, d->inCtx, 0);
    volatile uint32_t* inEp = Ctx(x, d->inCtx, 2);
    volatile uint32_t* outEp = Ctx(x, d->devCtx, 1);
    icc[1] = 1u << 1;
    for (uint32_t i = 0; i < x->ctxSize / 4; i++) inEp[i] = outEp[i];
    inEp[1] = (inEp[1] & 0xFFFFu) | (mps << 16);
    uint32_t code = 0, slot = 0;
    CmdSubmit(x, Phys(d->inCtx), 0, (TRB_CMD_EVAL_CONTEXT << 10) | (d->slotId << 24));
    if (!CmdWait(x, &code, &slot) || code != 1) { gonj_logf("usb: Evaluate Context failed, code %u", code); return false; }
    d->ep0Mps = mps;
    return true;
}

static bool IdentifyDevice(Xhci* x, Dev* d) {
    DeviceDesc* dd = (DeviceDesc*) d->ctrlBuf;
    if (!GetDescriptor(x, d, USB_DESC_DEVICE, 0, 8, dd)) return false;
    uint32_t mps = d->speed >= 4 ? (1u << dd->bMaxPacketSize0) : dd->bMaxPacketSize0;
    if (mps != d->ep0Mps && !EvaluateEp0(x, d, mps)) return false;
    if (!GetDescriptor(x, d, USB_DESC_DEVICE, 0, sizeof(DeviceDesc), dd)) return false;
    d->devClass = dd->bDeviceClass;
    gonj_logf("usb: device VID %04x PID %04x, class %u, ep0 mps %u", dd->idVendor, dd->idProduct, dd->bDeviceClass, d->ep0Mps);
    return true;
}

static bool AddressDevice(Xhci* x, uint32_t slotId, uint32_t rootPort, uint32_t speed, Dev* parent, uint32_t parentPort) {
    Dev* dev = malloc(sizeof(Dev));
    if (!dev) return false;
    memset(dev, 0, sizeof(Dev));
    dev->slotId = slotId; dev->port = rootPort; dev->speed = speed;
    dev->parentSlot = parent ? parent->slotId : 0;
    dev->parentPort = parentPort;
    dev->depth = parent ? parent->depth + 1 : 0;
    dev->routeString = parent ? (parent->routeString | (parentPort << (4 * parent->depth))) : 0;
    if (parent) {
        if (parent->speed == 3) { dev->ttSlot = parent->slotId; dev->ttPort = parentPort; }
        else                    { dev->ttSlot = parent->ttSlot; dev->ttPort = parent->ttPort; }
        parent->childSlot[parentPort - 1] = (uint8_t) slotId;
    }
    x->devs[slotId] = dev;              // registered early so teardown can clean up

    dev->devCtx = DmaPage(); dev->inCtx = DmaPage(); dev->ep0Ring = DmaPage(); dev->ctrlBuf = DmaPage();
    dev->ep0Mps = DefaultEp0Mps(speed);
    if (!dev->devCtx || !dev->inCtx || !dev->ep0Ring || !dev->ctrlBuf) return false;

    dev->ep0Cycle = 1;
    dev->ep0Ring[RING_TRBS - 1].param = Phys(dev->ep0Ring);
    dev->ep0Ring[RING_TRBS - 1].control = (TRB_LINK << 10) | TRB_TC;

    volatile uint32_t* icc = Ctx(x, dev->inCtx, 0);
    icc[0] = 0;
    icc[1] = (1u << 0) | (1u << 1);
    volatile uint32_t* slot = Ctx(x, dev->inCtx, 1);
    slot[0] = dev->routeString | (speed << 20) | (1u << 27);
    slot[1] = (rootPort + 1) << 16;
    slot[2] = (speed <= 2) ? (dev->ttSlot | (dev->ttPort << 8)) : 0;
    volatile uint32_t* ep0 = Ctx(x, dev->inCtx, 2);
    ep0[1] = (3u << 1) | (4u << 3) | (dev->ep0Mps << 16);
    ep0[2] = (uint32_t) Phys(dev->ep0Ring) | 1;
    ep0[3] = (uint32_t)(Phys(dev->ep0Ring) >> 32);
    ep0[4] = 8;
    x->dcbaa[slotId] = Phys(dev->devCtx);

    uint32_t code = 0, evSlot = 0;
    CmdSubmit(x, Phys(dev->inCtx), 0, (TRB_CMD_ADDRESS_DEVICE << 10) | (slotId << 24));
    if (!CmdWait(x, &code, &evSlot)) { gonj_log("usb: Address Device timed out"); return false; }
    if (code != 1) { gonj_logf("usb: Address Device failed, code %u", code); return false; }
    DelayMs(5);
    volatile uint32_t* outSlot = Ctx(x, dev->devCtx, 0);
    gonj_logf("usb: slot %u addressed: usb addr %u", slotId, outSlot[3] & 0xFF);
    return true;
}

static bool ReadConfigDescriptor(Xhci* x, Dev* d, uint16_t* totalOut) {
    uint8_t* buf = d->ctrlBuf;
    if (!GetDescriptor(x, d, USB_DESC_CONFIG, 0, sizeof(ConfigDesc), buf)) return false;
    uint16_t total = ((ConfigDesc*) buf)->wTotalLength;
    if (total < sizeof(ConfigDesc) || total > 4096) { gonj_logf("usb: bad config descriptor length %u", total); return false; }
    if (!GetDescriptor(x, d, USB_DESC_CONFIG, 0, total, buf)) return false;
    *totalOut = total;
    return true;
}

static bool AddIntrEndpoint(Xhci* x, Dev* d, const IntrEp* e, uint32_t ttt, volatile TRB** ringOut, uint8_t** bufOut, uint32_t* dciOut) {
    uint32_t dci = (e->epAddress & 0xFu) * 2 + ((e->epAddress & 0x80) ? 1 : 0);
    volatile TRB* ring = DmaPage();
    uint8_t* buf = DmaPage();
    if (!ring || !buf) { DmaFree(ring); DmaFree(buf); return false; }
    ring[RING_TRBS - 1].param = Phys(ring);
    ring[RING_TRBS - 1].control = (TRB_LINK << 10) | TRB_TC;

    memset(d->inCtx, 0, 4096);
    volatile uint32_t* icc = Ctx(x, d->inCtx, 0);
    icc[1] = (1u << 0) | (1u << dci);
    volatile uint32_t* inSlot = Ctx(x, d->inCtx, 1);
    volatile uint32_t* outSlot = Ctx(x, d->devCtx, 0);
    for (uint32_t i = 0; i < x->ctxSize / 4; i++) inSlot[i] = outSlot[i];
    inSlot[0] = (inSlot[0] & ~(0x1Fu << 27)) | (dci << 27);
    if (d->isHub) {
        inSlot[0] |= (1u << 26);
        inSlot[1] = (inSlot[1] & 0x00FFFFFFu) | (d->hubPorts << 24);
        inSlot[2] = (inSlot[2] & ~(3u << 16)) | (ttt << 16);
    }
    volatile uint32_t* ep = Ctx(x, d->inCtx, dci + 1);
    ep[0] = EpInterval(d->speed, e->epInterval) << 16;
    ep[1] = (3u << 1) | (7u << 3) | ((uint32_t) e->epMaxPacket << 16);
    ep[2] = (uint32_t) Phys(ring) | 1;
    ep[3] = (uint32_t)(Phys(ring) >> 32);
    ep[4] = e->epMaxPacket | ((uint32_t) e->epMaxPacket << 16);

    uint32_t code = 0, slot = 0;
    CmdSubmit(x, Phys(d->inCtx), 0, (TRB_CMD_CONF_ENDPOINT << 10) | (d->slotId << 24));
    if (!CmdWait(x, &code, &slot) || code != 1) {
        gonj_logf("usb: Configure Endpoint failed, code %u", code);
        DmaFree(ring); DmaFree(buf);
        return false;
    }
    *ringOut = ring; *bufOut = buf; *dciOut = dci;
    return true;
}

static void QueueIntr(Xhci* x, Dev* d, volatile TRB* ring, uint32_t* enq, uint32_t* cycle, uint32_t dci, uint8_t* buf, uint32_t len) {
    memset(buf, 0, len);
    RingPush(ring, enq, cycle, Phys(buf), len, (TRB_NORMAL << 10) | TRB_ISP | TRB_IOC);
    Barrier();
    Wr32(x->db, 4 * d->slotId, dci);
}

// ---------------------------------------------------------------- keyboard device side
static void KbdQueue(Xhci* x, Dev* d) { QueueIntr(x, d, d->kbdRing, &d->kbdEnq, &d->kbdCycle, d->kbdDci, d->kbdBuf, 8); }

static void KeyboardEvent(Xhci* x, Dev* d, uint32_t code) {
    if (code != 1 && code != 13) {
        gonj_logf("usb: keyboard transfer error, code %u", code);
        d->kbdActive = false; d->kbdRecover = true; d->kbdLastCode = code;
        return;
    }
    d->kbdFailures = 0;
    Report(d->kbdBuf);
    KbdQueue(x, d);
}

static void RingRewind(Dev* d) {
    memset((void*) d->kbdRing, 0, 4096);
    d->kbdRing[RING_TRBS - 1].param = Phys(d->kbdRing);
    d->kbdRing[RING_TRBS - 1].control = (TRB_LINK << 10) | TRB_TC;
    d->kbdEnq = 0;
    d->kbdCycle = 1;
}

static bool KeyboardRecover(Xhci* x, Dev* d) {
    d->kbdRecover = false;
    volatile uint32_t* outEp = Ctx(x, d->devCtx, d->kbdDci);
    uint32_t state = outEp[0] & 7, code = 0, slot = 0;
    gonj_logf("usb: recovering keyboard endpoint (code %u, ep state %u)", d->kbdLastCode, state);
    if (state == 2) {
        CmdSubmit(x, 0, 0, (TRB_CMD_RESET_ENDPOINT << 10) | (d->kbdDci << 16) | (d->slotId << 24));
        if (!CmdWait(x, &code, &slot) || code != 1) return false;
        state = outEp[0] & 7;
    }
    if (state == 3) {
        RingRewind(d);
        CmdSubmit(x, Phys(d->kbdRing) | 1, 0, (TRB_CMD_SET_TR_DEQUEUE << 10) | (d->kbdDci << 16) | (d->slotId << 24));
        if (!CmdWait(x, &code, &slot) || code != 1) return false;
    } else if (state != 1) {
        return false;
    }
    if (d->kbdLastCode == 6) (void) SendRequest(x, d, 0x02, USB_REQ_CLEAR_FEATURE, 0, d->kbd.epAddress);
    d->kbdActive = true;
    KbdQueue(x, d);
    return true;
}

static bool KeyboardSetup(Xhci* x, Dev* d) {
    uint16_t total;
    if (!ReadConfigDescriptor(x, d, &total)) return false;
    IntrEp kbd;
    if (!FindIntrEp(d->ctrlBuf, total, USB_CLASS_HID, HID_SUBCLASS_BOOT, HID_PROTOCOL_KEYBOARD, &kbd)) {
        gonj_log("usb: no HID boot keyboard on this device");
        d->noKbd = true;
        return false;
    }
    gonj_logf("usb: HID boot keyboard: config %u, interface %u, ep %02x, mps %u, interval %u",
              kbd.configValue, kbd.interfaceNumber, kbd.epAddress, kbd.epMaxPacket, kbd.epInterval);
    if (!SendRequest(x, d, 0x00, USB_REQ_SET_CONFIGURATION, kbd.configValue, 0)) return false;
    if (!SendRequest(x, d, 0x21, HID_REQ_SET_PROTOCOL, 0, kbd.interfaceNumber)) return false;
    (void) SendRequest(x, d, 0x21, HID_REQ_SET_IDLE, 0, kbd.interfaceNumber);
    d->kbd = kbd;
    d->hasKbd = true;
    return true;
}

static bool KeyboardStart(Xhci* x, Dev* d) {
    if (!AddIntrEndpoint(x, d, &d->kbd, 0, &d->kbdRing, &d->kbdBuf, &d->kbdDci)) return false;
    d->kbdCycle = 1;
    d->kbdActive = true;
    KbdQueue(x, d);
    gonj_logf("usb: keyboard ready (endpoint DCI %u)", d->kbdDci);
    return true;
}

// ---------------------------------------------------------------- hubs
static void BringUpDevice(Xhci* x, uint32_t rootPort, uint32_t speed, Dev* parent, uint32_t parentPort);

static bool HubGetPortStatus(Xhci* x, Dev* hub, uint32_t port, uint16_t* status, uint16_t* change) {
    SetupPacket p = { .bmRequestType = 0xA3, .bRequest = USB_REQ_GET_STATUS, .wValue = 0, .wIndex = (uint16_t) port, .wLength = 4 };
    if (!ControlTransfer(x, hub, &p, hub->ctrlBuf)) return false;
    const uint16_t* w = (const uint16_t*) hub->ctrlBuf;
    *status = w[0];
    *change = w[1];
    return true;
}

static bool HubPortFeature(Xhci* x, Dev* hub, uint32_t port, uint8_t request, uint16_t feature) {
    return SendRequest(x, hub, 0x23, request, feature, (uint16_t) port);
}

static void HubQueue(Xhci* x, Dev* d) { QueueIntr(x, d, d->hubRing, &d->hubEnq, &d->hubCycle, d->hubDci, d->hubBuf, d->hubLen); }

static void HubEvent(Xhci* x, Dev* d, uint32_t code) {
    if (code != 1 && code != 13) {
        gonj_logf("usb: hub transfer error, code %u", code);
        d->hubActive = false; d->hubRecover = true;
        return;
    }
    uint32_t map = d->hubBuf[0] | (d->hubBuf[1] << 8) | (d->hubBuf[2] << 16) | ((uint32_t) d->hubBuf[3] << 24);
    d->hubPending |= map & d->hubMask;
    HubQueue(x, d);
}

static bool HubSetup(Xhci* x, Dev* d) {
    if (d->speed >= 4) { gonj_log("usb: SuperSpeed hubs are not supported yet"); return false; }
    if (d->depth >= 5) { gonj_log("usb: hubs nested too deep"); return false; }
    uint16_t total;
    if (!ReadConfigDescriptor(x, d, &total)) return false;
    IntrEp ep;
    if (!FindIntrEp(d->ctrlBuf, total, USB_CLASS_HUB, USB_ANY, USB_ANY, &ep)) { gonj_log("usb: hub has no status-change endpoint"); return false; }
    if (!SendRequest(x, d, 0x00, USB_REQ_SET_CONFIGURATION, ep.configValue, 0)) return false;

    SetupPacket p = { .bmRequestType = 0xA0, .bRequest = USB_REQ_GET_DESCRIPTOR, .wValue = USB_DESC_HUB << 8, .wIndex = 0, .wLength = 9 };
    if (!ControlTransfer(x, d, &p, d->ctrlBuf)) return false;
    const uint8_t* h = d->ctrlBuf;
    uint32_t ports = h[2], chars = h[3] | (h[4] << 8), pwrGood = h[5];
    if (ports == 0) return false;
    if (ports > 15) ports = 15;
    d->hubPorts = ports;
    d->hubMask = ((1u << (ports + 1)) - 1) & ~1u;

    d->isHub = true;
    if (!AddIntrEndpoint(x, d, &ep, (chars >> 5) & 3, &d->hubRing, &d->hubBuf, &d->hubDci)) return false;
    d->hubCycle = 1;
    d->hubLen = ep.epMaxPacket;

    for (uint32_t port = 1; port <= ports; port++) (void) HubPortFeature(x, d, port, USB_REQ_SET_FEATURE, HUB_FEAT_PORT_POWER);
    DelayMs(pwrGood * 2 + 20);
    d->hubActive = true;
    d->hubPending = d->hubMask;
    HubQueue(x, d);
    gonj_logf("usb: hub ready, %u ports (depth %u)", ports, d->depth);
    return true;
}

static void EnumerateHubPort(Xhci* x, Dev* hub, uint32_t port) {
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
    if (!done) { gonj_logf("usb: hub port %u reset timed out", port); return; }
    (void) HubPortFeature(x, hub, port, USB_REQ_CLEAR_FEATURE, HUB_FEAT_C_PORT_BASE + 4);
    (void) HubPortFeature(x, hub, port, USB_REQ_CLEAR_FEATURE, HUB_FEAT_C_PORT_BASE + 0);
    if (!(status & HUB_PS_ENABLE)) { gonj_logf("usb: hub port %u not enabled after reset", port); return; }
    DelayMs(10);
    uint32_t speed = (status & HUB_PS_HIGH_SPEED) ? 3 : (status & HUB_PS_LOW_SPEED) ? 2 : 1;
    gonj_logf("usb: hub port %u enabled, speed id %u", port, speed);
    BringUpDevice(x, hub->port, speed, hub, port);
}

static void ServiceHubPort(Xhci* x, Dev* hub, uint32_t port) {
    if (port == 0 || port > 15) return;
    uint16_t status, change;
    if (!HubGetPortStatus(x, hub, port, &status, &change)) return;
    for (uint32_t n = 0; n < 5; n++)
        if (change & (1u << n)) (void) HubPortFeature(x, hub, port, USB_REQ_CLEAR_FEATURE, HUB_FEAT_C_PORT_BASE + n);

    bool connected = (status & HUB_PS_CONNECTION) != 0;
    uint32_t child = hub->childSlot[port - 1];
    if (child && !x->devs[child]) child = 0;
    if (child && (!connected || (change & HUB_PC_CONNECTION))) {
        gonj_logf("usb: device removed from hub port %u", port);
        TeardownDevice(x, x->devs[child]);
        child = 0;
    }
    if (!child && connected) {
        gonj_logf("usb: device connected on hub port %u", port);
        EnumerateHubPort(x, hub, port);
    }
}

static void ServiceHubs(Xhci* x) {
    for (uint32_t s = 1; s <= x->maxSlots; s++) {
        Dev* d = x->devs[s];
        if (!d || !d->isHub) continue;
        while (d->hubPending) {
            uint32_t port = (uint32_t) __builtin_ctz(d->hubPending);
            d->hubPending &= ~(1u << port);
            ServiceHubPort(x, d, port);
            if (x->devs[s] != d) break;
        }
    }
}

// ---------------------------------------------------------------- bring-up and servicing
static void BringUpDevice(Xhci* x, uint32_t rootPort, uint32_t speed, Dev* parent, uint32_t parentPort) {
    uint32_t slot = EnableSlot(x);
    if (slot == 0) return;
    if (!AddressDevice(x, slot, rootPort, speed, parent, parentPort)) {
        if (x->devs[slot]) TeardownDevice(x, x->devs[slot]);
        else               (void) DisableSlot(x, slot);
        return;
    }
    Dev* dev = x->devs[slot];
    if (!IdentifyDevice(x, dev)) { TeardownDevice(x, dev); return; }
    if (dev->devClass == USB_CLASS_HUB) { if (!HubSetup(x, dev)) TeardownDevice(x, dev); return; }
    if (!KeyboardSetup(x, dev)) { if (!dev->noKbd) TeardownDevice(x, dev); return; }
    if (!KeyboardStart(x, dev)) TeardownDevice(x, dev);
}

static void RequestReenumerate(Xhci* x, uint32_t rootPort, uint32_t parentSlot, uint32_t parentPort) {
    if (parentSlot && x->devs[parentSlot]) {
        x->devs[parentSlot]->hubPending |= 1u << parentPort;
    } else {
        x->portForceReset[rootPort] = true;
        x->portPending[rootPort] = true;
    }
}

static void ServicePort(Xhci* x, uint32_t port) {
    uint32_t sc = Rd32(x->op, OP_PORTSC(port));
    Wr32(x->op, OP_PORTSC(port), (sc & PORTSC_KEEP) | (sc & PORTSC_CHANGES));
    bool connected = (sc & PORTSC_CCS) != 0;
    bool force = x->portForceReset[port];
    x->portForceReset[port] = false;

    Dev* d = DeviceOnPort(x, port);
    if (d && (!connected || (sc & PORTSC_CSC))) {
        gonj_logf("usb: device removed from port %u", port + 1);
        TeardownDevice(x, d);
        d = NULL;
    }
    if (!d && connected) {
        gonj_logf("usb: device connected on port %u", port + 1);
        DelayMs(100);
        uint32_t after = Rd32(x->op, OP_PORTSC(port));
        if (!(after & PORTSC_CCS)) return;
        if ((force || !(after & PORTSC_PED)) && !PortReset(x, port)) { gonj_logf("usb: port %u reset failed", port + 1); return; }
        after = Rd32(x->op, OP_PORTSC(port));
        uint32_t speed = (after >> 10) & 0xF;
        gonj_logf("usb: port %u enabled, speed id %u", port + 1, speed);
        PumpEvents(x);
        BringUpDevice(x, port, speed, NULL, 0);
    }
}

static void ServicePorts(Xhci* x) {
    for (uint32_t p = 0; p < x->maxPorts; p++) {
        if (!x->portPending[p]) continue;
        x->portPending[p] = false;
        ServicePort(x, p);
    }
}

static void ServiceDevices(Xhci* x) {
    for (uint32_t s = 1; s <= x->maxSlots; s++) {
        Dev* d = x->devs[s];
        if (!d || (!d->kbdRecover && !d->hubRecover)) continue;
        if (d->hubRecover) {
            uint32_t rp = d->port, ps = d->parentSlot, pp = d->parentPort;
            gonj_log("usb: hub endpoint failed, re-enumerating");
            TeardownDevice(x, d);
            RequestReenumerate(x, rp, ps, pp);
            continue;
        }
        if (!(Rd32(x->op, OP_PORTSC(d->port)) & PORTSC_CCS)) { d->kbdRecover = false; continue; }
        if (++d->kbdFailures <= 3 && KeyboardRecover(x, d)) continue;
        uint32_t rp = d->port, ps = d->parentSlot, pp = d->parentPort;
        gonj_log("usb: recovery failed, re-enumerating");
        TeardownDevice(x, d);
        RequestReenumerate(x, rp, ps, pp);
    }
}

static void UsbPoll(void) {
    Xhci* x = &X;
    if (!g_ready || x->servicing) return;
    PumpEvents(x);
    KeyboardTick();
    x->servicing = true;
    ServicePorts(x);
    ServiceHubs(x);
    ServiceDevices(x);
    x->servicing = false;
}

static bool UsbInit(uint64_t barSize) {
    Xhci* x = &X;
    x->cap = gonj_mmio_map(H_BAR, 0, barSize);
    if (!x->cap) { gonj_log("usb: cannot map controller registers"); return false; }

    uint32_t capLen = x->cap[CAP_CAPLENGTH];
    uint32_t hcs1 = Rd32(x->cap, CAP_HCSPARAMS1), hcs2 = Rd32(x->cap, CAP_HCSPARAMS2), hcc1 = Rd32(x->cap, CAP_HCCPARAMS1);
    x->op = x->cap + capLen;
    x->rt = x->cap + (Rd32(x->cap, CAP_RTSOFF) & ~0x1Fu);
    x->db = x->cap + (Rd32(x->cap, CAP_DBOFF) & ~0x3u);
    x->maxSlots = hcs1 & 0xFF;
    x->maxPorts = hcs1 >> 24;
    x->s64 = hcc1 & 1;
    x->ctxSize = (hcc1 & (1u << 2)) ? 64 : 32;
    if (x->maxSlots > 255) x->maxSlots = 255;
    if (x->maxPorts > 255) x->maxPorts = 255;

    if (!WaitReg(x->op, OP_USBSTS, STS_CNR, 0, 1000)) return false;
    if (!(Rd32(x->op, OP_USBSTS) & STS_HCH)) {
        Wr32(x->op, OP_USBCMD, Rd32(x->op, OP_USBCMD) & ~CMD_RS);
        if (!WaitReg(x->op, OP_USBSTS, STS_HCH, STS_HCH, 100)) return false;
    }
    Wr32(x->op, OP_USBCMD, CMD_HCRST);
    if (!WaitReg(x->op, OP_USBCMD, CMD_HCRST, 0, 1000)) return false;
    if (!WaitReg(x->op, OP_USBSTS, STS_CNR, 0, 1000)) return false;
    if (!(Rd32(x->op, OP_PAGESIZE) & 1)) return false;
    Wr32(x->op, OP_CONFIG, x->maxSlots);

    x->dcbaa = DmaPage();
    if (!x->dcbaa) return false;
    uint32_t spb = (((hcs2 >> 21) & 0x1F) << 5) | ((hcs2 >> 27) & 0x1F);
    if (spb) {
        uint64_t* arr = DmaPage();
        if (!arr || spb > 512) { gonj_logf("usb: cannot provide %u scratchpad pages", spb); return false; }
        for (uint32_t i = 0; i < spb; i++) {
            void* page = DmaPage();
            if (!page) { gonj_log("usb: out of DMA memory for scratchpad"); return false; }
            arr[i] = Phys(page);
        }
        x->dcbaa[0] = Phys(arr);
    }
    Wr64(x->op, OP_DCBAAP, Phys(x->dcbaa));

    x->cmdRing = DmaPage();
    if (!x->cmdRing) return false;
    x->cmdCycle = 1;
    x->cmdRing[RING_TRBS - 1].param = Phys(x->cmdRing);
    x->cmdRing[RING_TRBS - 1].control = (TRB_LINK << 10) | TRB_TC;
    Wr64(x->op, OP_CRCR, Phys(x->cmdRing) | 1);

    x->evRing = DmaPage();
    ERSTEntry* erst = DmaPage();
    if (!x->evRing || !erst) return false;
    x->evCycle = 1;
    erst[0].base = Phys(x->evRing);
    erst[0].size = RING_TRBS;
    Wr32(x->rt, RT_ERSTSZ, 1);
    Wr64(x->rt, RT_ERDP, Phys(x->evRing));
    Wr64(x->rt, RT_ERSTBA, Phys(erst));

    Wr32(x->op, OP_USBCMD, CMD_RS);
    if (!WaitReg(x->op, OP_USBSTS, STS_HCH, 0, 100)) return false;

    CmdSubmit(x, 0, 0, TRB_CMD_NOOP << 10);
    uint32_t code = 0, slot = 0;
    if (!CmdWait(x, &code, &slot)) { gonj_log("usb: NOOP timed out"); return false; }

    DelayMs(50);
    for (uint32_t i = 0; i < x->maxPorts; i++) {
        uint32_t sc = Rd32(x->op, OP_PORTSC(i));
        if (!(sc & PORTSC_PP)) Wr32(x->op, OP_PORTSC(i), (sc & PORTSC_KEEP) | PORTSC_PP);
        x->portPending[i] = true;
    }
    g_ready = true;
    gonj_logf("usb: xHCI up, %u slots, %u ports", x->maxSlots, x->maxPorts);
    return true;
}

int gonj_main(uint64_t barSize) {
    volatile uint16_t* cfg = gonj_mmio_map(H_CFG, 0, 4096);
    if (!cfg) { gonj_log("usb: cannot map config space"); return 1; }
    cfg[2] |= (1u << 1) | (1u << 2);                    // memory space + bus master

    g_pool = gonj_dma_alloc(H_DMA, (uint64_t) POOL_PAGES * 4096, &g_poolPhys);
    if (!g_pool) { gonj_log("usb: cannot allocate DMA memory"); return 1; }
    if (!UsbInit(barSize)) { gonj_log("usb: controller init failed"); return 1; }

    for (;;) {
        UsbPoll();
        gonj_sleep(1);
    }
}
