#include "console.h"
#include "ipc.h"
#include "../graphics/terminal.h"
#include "../input/input.h"
#include "../paging/address_space.h"

// runs with IF=0, so keep each call short
#define WRITE_MAX 512

static bool g_claimed;

bool Console_Claimed(void) { return g_claimed; }

void Console_GrantRoot(Process* p) {
    Cap c = { .type = CAP_CONSOLE, .rights = R_USE | R_RECV | R_DUP };
    (void) Ipc_CapInstall(p, c);
    g_claimed = true;
    INPUT_Flush();
    Term_ClearBg();
    Term_ResetCursor();
}

static void PutByte(uint8_t b) {
    switch (b) {
    case '\n': Term_NextLine(); break;
    case '\b': Term_ClearChar(); break;
    case '\t': Term_PutTab(); break;
    case '\r': break;
    case '\f': Term_ClearBg(); Term_ResetCursor(); break;
    default:   Term_PutChar(b >= 0x20 && b < 0x7F ? (char) b : '?'); break;
    }
}

static int64_t Write(Process* p, uint64_t ptr, uint64_t len) {
    if (len > WRITE_MAX) return E_INVAL;
    char buf[WRITE_MAX];
    if (len && !AS_CopyFromUser(p->as, ptr, buf, len)) return E_INVAL;
    for (uint64_t i = 0; i < len; i++) PutByte((uint8_t) buf[i]);
    return (int64_t) len;
}

// One key press that produces a character, 0 if there is none.
static int64_t Read(void) {
    KeyEvent e;
    while (INPUT_Pop(INPUT_OWNER_TERMINAL, &e)) {
        char c = KEY_EVENT_CHAR(e);
        if (c == 0) continue;
        return 0x10000 | ((int64_t)(uint8_t) c << 8) | KEY_EVENT_MODS(e);
    }
    return 0;
}

int64_t Console_Syscall(TrapFrame* tf) {
    Process* p = Proc_Current();
    if (!p) return E_INVAL;
    int64_t err;

    switch (tf->rax) {
    case SYS_CONSOLE_WRITE:
        if (!Ipc_CapGet(p, tf->rdi, CAP_CONSOLE, R_USE, &err)) return err;
        return Write(p, tf->rsi, tf->rdx);
    case SYS_CONSOLE_READ:
        if (!Ipc_CapGet(p, tf->rdi, CAP_CONSOLE, R_RECV, &err)) return err;
        return Read();
    case SYS_CONSOLE_INFO:
        if (!Ipc_CapGet(p, tf->rdi, CAP_CONSOLE, R_USE, &err)) return err;
        return (int64_t)(((Term_GetScreenWidth() / 8 - 1) << 16) | (Term_GetScreenHeight() / 16 - 3));
    default:
        return E_INVAL;
    }
}
