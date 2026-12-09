#include "../io/register.h"
#include "../graphics/basic_graphics.h"
#include "keyboard.h"
#include "xhci.h"
#include "../memory.h"
#include "../userinput/keyboard.h"
#include <stdint.h>

#define MOD_SHIFT        (0x02 | 0x20)
#define MOD_OTHER        (0x01 | 0x04 | 0x08 | 0x10 | 0x40 | 0x80)
#define USAGE_ROLLOVER   0x01
#define USAGE_CAPSLOCK   0x39
#define REPEAT_DELAY_MS  500
#define REPEAT_RATE_MS   33

static const char kNormal[] =
    "\0\0\0\0"
    "abcdefghijklmnopqrstuvwxyz"
    "1234567890"
    "\n\0\b\t "
    "-=[]\\#;'`,./";

static const char kShifted[] =
    "\0\0\0\0"
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
    "!@#$%^&*()"
    "\n\0\b\t "
    "_+{}|~:\"~<>?";

// Keypad usages 0x54..0x63 (assumes NumLock on).
static const char kKeypad[] = "/*-+\n1234567890.";

_Static_assert(sizeof(kNormal)  - 1 == 0x39, "normal table must cover usages 0x00-0x38");
_Static_assert(sizeof(kShifted) - 1 == 0x39, "shifted table must cover usages 0x00-0x38");
_Static_assert(sizeof(kKeypad)  - 1 == 16,   "keypad table must cover usages 0x54-0x63");

static uint8_t  g_prevKeys[6];
static uint8_t  g_mods;
static bool     g_caps;
static uint8_t  g_repeatUsage;
static uint64_t g_nextRepeat;

// Milliseconds since boot, from whichever timer is alive.
static uint64_t Now(void) {
    return APIC_IsEnabled() ? APIC_GetUptimeMs() : PIT_GetUptimeMs();
}

// Maps a usage ID to ASCII, or 0 for keys that produce no character.
// Caps Lock only flips letters; shift flips everything.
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

void USB_KeyboardReset(void) {
    MEM_Set(g_prevKeys, 0, sizeof(g_prevKeys));
    g_mods = 0;
    g_repeatUsage = 0;
}

void USB_KeyboardRingRewind(XHCIDevice *d) {
    MEM_Set((void*) d->kbdRing, 0, MEM_FRAME_SIZE);
    d->kbdRing[RING_TRBS - 1].param = (uint64_t) d->kbdRing;
    d->kbdRing[RING_TRBS - 1].control = (TRB_LINK << 10) | TRB_TC;
    d->kbdEnq   = 0;
    d->kbdCycle = 1;
}


// Boot report: [modifiers, reserved, key1..key6]. Keys that are new compared
// to the previous report are presses; keys that disappeared are releases.
void USB_KeyboardReport(const uint8_t r[8]) {
    const uint8_t* keys = r + 2;
    if (keys[0] == USAGE_ROLLOVER) return;

    g_mods = r[0];
    bool shift = (g_mods & MOD_SHIFT) != 0;

    for (int i = 0; i < 6; i++) {
        uint8_t u = keys[i];
        if (u == 0 || InList(g_prevKeys, u)) continue;

        if (u == USAGE_CAPSLOCK) { g_caps = !g_caps; continue; }
        if (g_mods & MOD_OTHER) continue;

        char c = Translate(u, shift, g_caps);
        if (c == 0) continue;

        UI_KB_Input(c);
        g_repeatUsage = u;
        g_nextRepeat  = Now() + REPEAT_DELAY_MS;
    }

    if (g_repeatUsage && !InList(keys, g_repeatUsage)) g_repeatUsage = 0;

    MEM_Copy(g_prevKeys, keys, 6);
}

// USB keyboards only report changes, so a held key is repeated by the host.
void USB_KeyboardTick(void) {
    if (!g_repeatUsage) return;
    uint64_t now = Now();
    if (now < g_nextRepeat) return;

    char c = Translate(g_repeatUsage, (g_mods & MOD_SHIFT) != 0, g_caps);
    if (c) UI_KB_Input(c);
    g_nextRepeat = now + REPEAT_RATE_MS;
}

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
        print("KBD: transfer error, code %u\n", code);
        d->kbdActive = false;
        d->kbdRecover = true;
        d->kbdLastCode = code;
        return;
    }
    d->kbdFailures = 0;
    USB_KeyboardReport(d->kbdBuf);
    KbdQueue(x, d);
}

bool USB_KeyboardRecover(XHCI *x, XHCIDevice *d) {
    d->kbdRecover = false;

    volatile uint32_t* outEp = XHCI_Ctx(x, d->devCtx, d->kbdDci);
    uint32_t state = outEp[0] & 7;
    uint32_t code, slot;
    print("USB: recovering keyboard endpoint (code %u, ep state %u)\n", d->kbdLastCode, state);

    if (state == 2) {
        XHCI_CmdSubmit(x, 0, 0, (TRB_CMD_RESET_ENDPOINT << 10) | (d->kbdDci << 16) | (d->slotId << 24));
        if (!XHCI_CmdWait(x, &code, &slot) || code != 1) return false;
        state = outEp[0] & 7;
    }

    if (state == 3) {
        USB_KeyboardRingRewind(d);
        XHCI_CmdSubmit(x, (uint64_t) d->kbdRing | 1, 0,
                  (TRB_CMD_SET_TR_DEQUEUE << 10) | (d->kbdDci << 16) | (d->slotId << 24));
        if (!XHCI_CmdWait(x, &code, &slot) || code != 1) return false;
    } else if (state != 1) {
        return false;
    }

    if (d->kbdLastCode == 6)
        (void) XHCI_SendRequest(x, d, 0x02, USB_REQ_CLEAR_FEATURE, 0, d->kbd.epAddress);

    d->kbdActive = true;
    KbdQueue(x, d);
    return true;
}

// Reads the full configuration descriptor, locates a HID boot keyboard and
// puts both the device and the keyboard interface into the state we want.
bool USB_KeyboardSetup(XHCI* x, XHCIDevice* d) {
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
        d->noKbd = true;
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
bool USB_KeyboardStart(XHCI* x, XHCIDevice* d) {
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
