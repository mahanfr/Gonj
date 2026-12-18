#include "gonj_ipc.h"

// Handle 0: receive side of the service endpoint. Nothing else.
int gonj_main(uint64_t arg) {
    (void) arg;
    for (;;) {
        gonj_msg m;
        if (gonj_recv(0, &m) < 0) return 1;
        if (m.handle != HANDLE_NONE) gonj_close((int) m.handle);
        if (m.reply == HANDLE_NONE) continue;
        int reply = (int) m.reply;
        m.data[0] *= 2;
        m.handle = HANDLE_NONE;
        gonj_reply(reply, &m);
    }
}
