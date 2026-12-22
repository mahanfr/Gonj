#include "gonj.h"
#include "gonj_ipc.h"
#include "lib/bootinfo.h"
#include <stdint.h>

#define SPAWNER 0
#define MMIO    1
#define DMA     5
#define FB      6

// init wires the system together; it is the only process that holds the root capabilities.
//   term  gets: the framebuffer, the receive side of the terminal endpoint.
//   pci   gets: spawner, MMIO, DMA, block receive, terminal send. It starts ahci and usb.
//   fsd   gets: block send, fs receive.
//   shell gets: terminal send, fs send.
// arg = address of the BootInfo page the kernel mapped for us.

static int64_t must_dup(int h, uint32_t rights, const char* what) {
    int64_t r = gonj_dup(h, rights);
    if (r < 0) gonj_logf("init: dup %s failed (%lld)", what, (long long) r);
    return r;
}

static void spawn(const char* name, uint64_t arg, const uint32_t* caps, int n) {
    int64_t r = gonj_spawn_caps(SPAWNER, name, arg, caps, (uint64_t) n);
    gonj_logf("init: %s -> %lld", name, (long long) r);
    for (int i = 0; i < n; i++) gonj_close((int) caps[i]);
}

int gonj_main(uint64_t arg) {
    const BootInfo* bi = (const BootInfo*) arg;
    int blk  = (int) gonj_ep_create();
    int fsEp = (int) gonj_ep_create();
    int term = (int) gonj_ep_create();
    if (blk < 0 || fsEp < 0 || term < 0) { gonj_log("init: ep_create failed"); return 1; }

    uint32_t termCaps[2] = { (uint32_t) must_dup(FB, R_USE | R_DUP, "framebuffer"),
                             (uint32_t) must_dup(term, R_RECV | R_DUP, "term recv") };
    spawn("term", (uint64_t) bi->width | ((uint64_t) bi->height << 16) | ((uint64_t) bi->pitch << 32), termCaps, 2);

    uint32_t pci[5] = { (uint32_t) must_dup(SPAWNER, R_SPAWN | R_DUP, "spawner"),
                        (uint32_t) must_dup(MMIO, R_USE | R_DUP, "mmio"),
                        (uint32_t) must_dup(DMA, R_USE | R_DUP, "dma"),
                        (uint32_t) must_dup(blk, R_RECV | R_DUP, "block recv"),
                        (uint32_t) must_dup(term, R_SEND | R_DUP, "term send") };
    spawn("pci", bi->ecam, pci, 5);

    uint32_t fsd[2] = { (uint32_t) must_dup(blk, R_SEND | R_DUP, "block send"),
                        (uint32_t) must_dup(fsEp, R_RECV | R_DUP, "fs recv") };
    spawn("fsd", 0, fsd, 2);

    uint32_t shell[2] = { (uint32_t) must_dup(term, R_SEND | R_DUP, "term send"),
                          (uint32_t) must_dup(fsEp, R_SEND | R_DUP, "fs send") };
    spawn("shell", 0, shell, 2);

    // from here on a dead server is visible to its clients as an error, not a hang
    gonj_close(blk);
    gonj_close(fsEp);
    gonj_close(term);
    return 0;
}
