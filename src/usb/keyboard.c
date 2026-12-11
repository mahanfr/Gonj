#include "../graphics/basic_graphics.h"
#include "keyboard.h"
#include "xhci.h"
#include "../memory.h"
#include "../input/input.h"
#include <stdint.h>

#define MOD_SHIFT        (0x02 | 0x20)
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

static KeyEvent Pack(uint8_t mods, char ch, const uint8_t keys[6]) {
    KeyEvent e = (uint64_t) mods | ((uint64_t)(uint8_t) ch << 8);
    for (int i = 0; i < 6; i++) e |= (uint64_t) keys[i] << (16 + 8 * i);
    return e;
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

void KeyboardReset(void) {
    MEM_Set(g_prevKeys, 0, sizeof(g_prevKeys));
    g_mods = 0;
    g_repeatUsage = 0;
}

static void RingRewind(XHCIDevice* d) {
    MEM_Set((void*) d->kbdRing, 0, MEM_FRAME_SIZE);
    d->kbdRing[RING_TRBS - 1].param = (uint64_t) d->kbdRing;
    d->kbdRing[RING_TRBS - 1].control = (TRB_LINK << 10) | TRB_TC;
    d->kbdEnq   = 0;
    d->kbdCycle = 1;
}

// Boot report: [modifiers, reserved, key1..key6]. Keys that are new compared
// to the previous report are presses; keys that disappeared are releases.
static void Report(const uint8_t r[8]) {
    const uint8_t* keys = r + 2;
    if (keys[0] == USAGE_ROLLOVER) return;

    uint8_t pressedMods = r[0] & (uint8_t) ~g_mods;
    g_mods = r[0];
    bool shift = (g_mods & MOD_SHIFT) != 0;

    if (pressedMods) INPUT_Push(Pack(g_mods, 0 ,keys));

    for (int i = 0; i < 6; i++) {
        uint8_t u = keys[i];
        if (u == 0 || InList(g_prevKeys, u)) continue;

        char c = 0;
        if (u == USAGE_CAPSLOCK) g_caps = !g_caps;
        else                     c = Translate(u, shift, g_caps);

        INPUT_Push(Pack(g_mods, c, keys));

        if (c) {
            g_repeatUsage = u;
            g_nextRepeat  = Now() + REPEAT_DELAY_MS;
        }
    }

    if (g_repeatUsage && !InList(keys, g_repeatUsage)) g_repeatUsage = 0;

    MEM_Copy(g_prevKeys, keys, 6);
}

// USB keyboards only report changes, so a held key is repeated by the host.
void KeyboardTick(void) {
    if (!g_repeatUsage) return;
    uint64_t now = Now();
    if (now < g_nextRepeat) return;

    char c = Translate(g_repeatUsage, (g_mods & MOD_SHIFT) != 0, g_caps);
    if (c) INPUT_Push(Pack(g_mods, c, g_prevKeys));
    g_nextRepeat = now + REPEAT_RATE_MS;
}

// Queues one Normal TRB for the next 8-byte report and rings the endpoint doorbell.
static void KbdQueue(XHCI* x, XHCIDevice* d) {
    XHCI_QueueIntr(x, d, d->kbdRing, &d->kbdEnq, &d->kbdCycle, d->kbdDci, d->kbdBuf, 8);
}

// A report arrived (or the transfer failed).
void KeyboardEvent(XHCI* x, XHCIDevice* d, uint32_t code) {
    if (code != 1 && code != 13) {
        print("KBD: transfer error, code %u\n", code);
        d->kbdActive = false;
        d->kbdRecover = true;
        d->kbdLastCode = code;
        return;
    }
    d->kbdFailures = 0;
    Report(d->kbdBuf);
    KbdQueue(x, d);
}

bool KeyboardRecover(XHCI* x, XHCIDevice* d) {
    d->kbdRecover = false;

    volatile uint32_t* outEp = XHCI_Ctx(x, d->devCtx, d->kbdDci);
    uint32_t state = outEp[0] & 7;
    uint32_t code = 0, slot = 0;
    print("USB: recovering keyboard endpoint (code %u, ep state %u)\n", d->kbdLastCode, state);

    if (state == 2) {
        XHCI_CmdSubmit(x, 0, 0, (TRB_CMD_RESET_ENDPOINT << 10) | (d->kbdDci << 16) | (d->slotId << 24));
        if (!XHCI_CmdWait(x, &code, &slot) || code != 1) return false;
        state = outEp[0] & 7;
    }

    if (state == 3) {
        RingRewind(d);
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
bool KeyboardSetup(XHCI* x, XHCIDevice* d) {
    uint16_t total;
    if (!XHCI_ReadConfigDescriptor(x, d, &total)) return false;

    USBIntrEp kbd;
    if (!FindIntrEp(d->ctrlBuf, total, USB_CLASS_HID, HID_SUBCLASS_BOOT, HID_PROTOCOL_KEYBOARD, &kbd)) {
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
bool KeyboardStart(XHCI* x, XHCIDevice* d) {
    if (!XHCI_AddIntrEndpoint(x, d, &d->kbd, 0, &d->kbdRing, &d->kbdBuf, &d->kbdDci)) return false;
    d->kbdCycle = 1;

    volatile uint32_t* outEp = XHCI_Ctx(x, d->devCtx, d->kbdDci);
    print("xHCI: keyboard endpoint DCI %u configured, state %u (1 = running)\n",
          d->kbdDci, outEp[0] & 7);

    d->kbdActive = true;
    KbdQueue(x, d);
    return true;
}
