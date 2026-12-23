#include "../gonj_ipc.h"
#include "../lib/proto/term.h"

#define H_TERM 0

int gonj_main(uint64_t arg) {
    (void) arg;
    int shm = (int) gonj_shm_create(4096);
    char* buf = gonj_shm_map(shm);
    if (!buf) return 1;

    gonj_msg m = { .label = TERM_SETBUF, .data = { 4096 }, .handle = (uint32_t) shm };
    if (gonj_call(H_TERM, &m) < 0 || m.data[0] != TERM_OK) return 1;

    static const char text[] = "hello from disk\n";
    memcpy(buf, text, sizeof(text) - 1);
    m = (gonj_msg){ .label = TERM_WRITE, .data = { sizeof(text) - 1 }, .handle = HANDLE_NONE };
    gonj_call(H_TERM, &m);
    return 0;
}
