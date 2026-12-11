#include "terminal.h"
#include "../memory/heap.h"
#include "../memory.h"
#include "../graphics/basic_graphics.h"
#include "../input/input.h"

#define MAX_TERM_BUFFER_SIZE 4098

static unsigned char* g_stdInBuffer;
static unsigned char* g_stdOutBuffer;
static uint32_t g_stdInLen;

void TerminalInit(void) {
    g_stdInBuffer = MEM_Malloc(MAX_TERM_BUFFER_SIZE);
    MEM_Set64(g_stdInBuffer, 0, MAX_TERM_BUFFER_SIZE);
    g_stdOutBuffer = MEM_Malloc(MAX_TERM_BUFFER_SIZE);
    MEM_Set64(g_stdOutBuffer, 0, MAX_TERM_BUFFER_SIZE);

    BG_SetBgColor(0xFF181818);
    BG_ClearBg();
    BG_ResetCursor();

    INPUT_Flush();
    INPUT_PushFocus(INPUT_OWNER_TERMINAL);
}

static void TerminalChar(char c) {
    switch (c) {
        case '\n':
            BG_NextLine();
            g_stdInLen = 0;
            break;
        case '\b':
            if (g_stdInLen) { g_stdInLen--; BG_ClearChar(); }
            break;
        case '\t':
            BG_PutTab();
            break;
        default:
            if (g_stdInLen < MAX_TERM_BUFFER_SIZE - 1) g_stdInBuffer[g_stdInLen++] = (unsigned char) c;
            BG_PutChar(c);
            break;
    }
}

void TerminalUpdate(void) {
    KeyEvent e;
    while(INPUT_Pop(INPUT_OWNER_TERMINAL, &e)) {
        char c = KEY_EVENT_CHAR(e);
        if (c == 0) continue;
        if (KEY_EVENT_MODS(e) & (KEY_MOD_CTRL | KEY_MOD_ALT | KEY_MOD_GUI)) continue;
        TerminalChar(c);
    }
}
