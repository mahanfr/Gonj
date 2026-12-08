#include "keyboard.h"
#include "kb_scancode_translation.h"
#include "keyboard.h"
#include "../graphics/basic_graphics.h"
#include <stdint.h>
#include <stdbool.h>

static bool g_IsLeftShiftPressed;
static bool g_IsRightShiftPressed;

void UI_KB_Input(char c) {
    switch (c) {
        case '\n': BG_NextLine();  break;
        case '\b': BG_ClearChar(); break;
        case '\t': BG_PutTab();    break;
        default:   BG_PutChar(c);  break;
    }
}

// Updates the shift state for modifier keys, handles enter/space/backspace
// directly, and otherwise translates and draws the resulting character.
void UI_Handle_Keyboard(uint8_t scancode) {
    switch (scancode) {
        case UI_KB_LEFT_SHIFT:
            g_IsLeftShiftPressed = true;
            return;
        case UI_KB_LEFT_SHIFT + 0x80:
            g_IsLeftShiftPressed = false;
            return;
        case UI_KB_RIGHT_SHIFT:
            g_IsRightShiftPressed = true;
            return;
        case UI_KB_RIGHT_SHIFT + 0x80:
            g_IsRightShiftPressed = false;
            return;
        case UI_KB_ENTER:     UI_KB_Input('\n'); return;
        case UI_KB_SPACEBAR:  UI_KB_Input(' ');  return;
        case UI_KB_BACKSPACE: UI_KB_Input('\b'); return;
    }

    char ascii = UI_KB_QWERTY_Translate(scancode, g_IsLeftShiftPressed | g_IsRightShiftPressed);

    if (ascii != 0) BG_PutChar(ascii);
}
