#include "gonj.h"
#include "gonj_ipc.h"
#include <stdint.h>

#define SPAWNER 0
#define MMIO    1

// First process. Starts the other bundle programs and reports what happened.
int gonj_main(uint64_t arg) {
    int pci = (int) gonj_derive(MMIO, arg, 1 << 20, R_USE | R_DUP);
    uint32_t pcicap = (uint32_t) pci;
    int64_t lister = gonj_spawn_caps(SPAWNER, "pcilist", 0, &pcicap, 1);
    gonj_close(pci);
    gonj_logf("init: pcilist -> %lld", (long long) lister);

    int ep = (int) gonj_ep_create();
    int events = (int) gonj_ep_create();
    uint32_t server = (uint32_t) gonj_dup(ep, R_RECV | R_DUP);

    int echo = (int) gonj_spawn_caps(SPAWNER, "echo", 0, &server, 1);
    gonj_close((int) server);
    if (echo < 0) {
        gonj_log("init: cannot start echo"); return 1;
    }
    gonj_watch(echo, events, 1);

    int client = (int) gonj_dup(ep, R_SEND);
    gonj_close(ep);

    for (uint64_t i = 0; i < 3; i++) {
        gonj_msg m = {.label = 1, .data = {i}, .handle = HANDLE_NONE};
        int64_t r = gonj_call(client, &m);
        gonj_logf("init: call %llu -> %lld, answer %llu", (unsigned long long) i,
                  (long long) r, (unsigned long long) m.data[0]);
    }

    gonj_kill(echo);
    gonj_msg ev;
    gonj_recv(events, &ev);
    gonj_logf("init: echo died, bits %llu", (unsigned long long) ev.data[0]);

    gonj_msg m = { .label = 1, .handle = HANDLE_NONE };
    gonj_logf("init: call after death -> %lld (expect -3)", (long long) gonj_call(client, &m));
    return 0;
}
