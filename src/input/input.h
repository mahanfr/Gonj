#ifndef INPUT_INPUT_HEADER
#define INPUT_INPUT_HEADER

#include <stdbool.h>
#include <stdint.h>

typedef uint64_t KeyEvent;

#define KEY_MOD_LCTRL  0x01
#define KEY_MOD_LSHIFT 0x02
#define KEY_MOD_LALT   0x04
#define KEY_MOD_LGUI   0x08
#define KEY_MOD_RCTRL  0x10
#define KEY_MOD_RSHIFT 0x20
#define KEY_MOD_RALT   0x40
#define KEY_MOD_RGUI   0x80
#define KEY_MOD_CTRL   (KEY_MOD_LCTRL  | KEY_MOD_RCTRL)
#define KEY_MOD_SHIFT  (KEY_MOD_LSHIFT | KEY_MOD_RSHIFT)
#define KEY_MOD_ALT    (KEY_MOD_LALT   | KEY_MOD_RALT)
#define KEY_MOD_GUI    (KEY_MOD_LGUI   | KEY_MOD_RGUI)

#define KEY_EVENT_MODS(e)   ((uint8_t)(e))
#define KEY_EVENT_CHAR(e)   ((char)((e) >> 8))
#define KEY_EVENT_KEY(e, i) ((uint8_t)((e) >> (16 + 8 * (i))))   // i = 0..5

static inline bool KEY_EVENT_HAS(KeyEvent e, uint8_t usage) {
    for (int i = 0; i < 6; i++) if (KEY_EVENT_KEY(e, i) == usage) return true;
    return false;
}

// Who may read the queue right now. Add your own apps here.
typedef enum {
    INPUT_OWNER_NONE = 0,
    INPUT_OWNER_TERMINAL,
    INPUT_OWNER_COUNT,
} InputOwner;

void       INPUT_Push(KeyEvent e);                    // producers: USB / PS/2
bool       INPUT_Pop(InputOwner who, KeyEvent* out);  // false if empty or `who` has no focus
void       INPUT_Flush(void);
void       INPUT_PushFocus(InputOwner who);           // new top priority
void       INPUT_PopFocus(void);                      // give focus back to the previous owner
InputOwner INPUT_GetFocus(void);

#endif // !INPUT_INPUT_HEADER
