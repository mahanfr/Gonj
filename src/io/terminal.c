#include "terminal.h"
#include "../memory/heap.h"
#include "../memory.h"
#include "../graphics/terminal.h"
#include "../input/input.h"
#include "../shell/shell.h"
#include "../ipc/console.h"

typedef struct { } TermColor;

static char* g_stdInBuffer;
static char* g_stdOutBuffer;
static uint32_t g_stdInLen;
static uint32_t g_stdOutLen;
static bool g_is_shell = false;
static bool g_parse_term_color = false;

char* GetStdOutBuffer(void) {
    return g_stdOutBuffer + g_stdOutLen;
}

void TerminalShellInit(void) {
    if (MEM_IsInitialized()) {
        g_stdInBuffer = MEM_Malloc(TERM_BUFFER_SIZE);
        MEM_Set64(g_stdInBuffer, 0, TERM_BUFFER_SIZE);
        g_stdOutBuffer = MEM_Malloc(TERM_BUFFER_SIZE);
        MEM_Set64(g_stdOutBuffer, 0, TERM_BUFFER_SIZE);
    }
    g_is_shell = true;
    INPUT_Flush();
    INPUT_PushFocus(INPUT_OWNER_TERMINAL);
    Term_SetBgColor(0xFF0A0047);
    Term_ClearBg();
    Term_SetColor(0xFF00FFD2);
    Term_ResetCursor();
    print("Gonj Kernel Interactive Shell\n");
    print("type 'help'; disks: 'lsblk', then 'mount <device>'\n");
    Shell_Prompt();
}

static void AdvanceBuffer(int buffer, char c) {
    if (MEM_IsInitialized() && g_is_shell) {
        if (buffer == STD_IN) {
            if (g_stdInLen < TERM_BUFFER_SIZE - 1) g_stdInBuffer[g_stdInLen++] = (unsigned char) c;
        } else if (buffer == STD_OUT) {
            if (g_stdOutLen < TERM_BUFFER_SIZE - 1) g_stdOutBuffer[g_stdOutLen++] = (unsigned char) c;
        }
    }
}

static void ReduceStdInBuffer(void) {
    if (!MEM_IsInitialized()) return;
    if (g_stdInLen) { g_stdInLen--; Term_ClearChar(); }
}

void TerminalChar(int buffer, char c) {
    switch (c) {
        case '\n':
            Term_NextLine();
            g_stdInLen = 0;
            break;
        case '\b':
            ReduceStdInBuffer();
            break;
        case '\t':
            Term_PutTab();
            break;
        default:
            AdvanceBuffer(buffer, c);
            Term_PutChar(c);
            break;
    }
}

// Pops key events; on Enter the typed line is copied out and handed to the shell.
void TerminalUpdate(void) {
    if (Console_Claimed()) return;
    KeyEvent e;
    while (INPUT_Pop(INPUT_OWNER_TERMINAL, &e)) {
        char c = KEY_EVENT_CHAR(e);
        if (c == 0) continue;
        if (KEY_EVENT_MODS(e) & (KEY_MOD_CTRL | KEY_MOD_ALT | KEY_MOD_GUI)) continue;

        if (c == '\n') {
            static char line[SHELL_LINE_MAX];
            uint32_t len = g_stdInBuffer ? g_stdInLen : 0;
            if (len > SHELL_LINE_MAX - 1) len = SHELL_LINE_MAX - 1;
            if (len) MEM_Copy(line, g_stdInBuffer, len);
            line[len] = 0;

            TerminalChar(STD_IN, '\n');
            Shell_Run(line);
            Shell_Prompt();
            continue;
        }
        TerminalChar(STD_IN, c);
    }
}

