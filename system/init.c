#include "gonj.h"
#include "gonj_ipc.h"
#include "lib/bootinfo.h"
#include "lib/proc/load.h"
#include "lib/proc/elf.h"
#include "lib/proto/fs.h"
#include "lib/proto/process.h"
#include <stdint.h>

#define SPAWNER 0
#define MMIO    1
#define MSI     4
#define DMA     5
#define FB      6
#define SHELL_PATH "sata0:/bin/shell.elf"
#define BOX_BYTES  65536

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

// Everything after the boot programs is loaded from disk.
static void start_shell(const uint32_t* caps, int n) {
    int fsEp = (int) caps[1];
    int shm = (int) gonj_shm_create(BOX_BYTES);
    char* box = gonj_shm_map(shm);
    if (!box) { gonj_log("init: no shared memory"); return; }

    gonj_msg m = { .label = FS_SETBUF, .data = { BOX_BYTES }, .handle = (uint32_t) shm };
    if (gonj_call(fsEp, &m) < 0 || m.data[0] != FS_OK) { gonj_log("init: fsd unavailable"); return; }

    uint64_t size;
    uint8_t* image = fs_load(fsEp, box, SHELL_PATH, &size);
    if (!image) { gonj_logf("init: %s", box); return; }

    const char* why = NULL;
    static const ProcessParams pp = {
        .stdIn = HANDLE_NONE, .stdOut = HANDLE_NONE, .stdErr = HANDLE_NONE,
        .fs = HANDLE_NONE, .net = HANDLE_NONE, .cmdline = "shell",
    };
    int64_t r = elf_spawn_block(SPAWNER, "shell", image, size, &pp, sizeof(pp), PARAMS_VA,
                            0, caps, (uint64_t) n, &why);
    free(image);
    if (r < 0) gonj_logf("init: shell: %s (%lld)", why, (long long) r);
    else       gonj_close((int) r);
}

int gonj_main(uint64_t arg) {
    const BootInfo* bi = (const BootInfo*) arg;
    int blk  = (int) gonj_ep_create();
    int fsEp = (int) gonj_ep_create();
    int term = (int) gonj_ep_create();
    int net  = (int) gonj_ep_create();
    if (blk < 0 || fsEp < 0 || term < 0 || net < 0) { gonj_log("init: ep_create failed"); return 1; }

    uint32_t termCaps[2] = { (uint32_t) must_dup(FB, R_USE | R_DUP, "framebuffer"),
                             (uint32_t) must_dup(term, R_RECV | R_DUP, "term recv") };
    spawn("term", (uint64_t) bi->width | ((uint64_t) bi->height << 16) | ((uint64_t) bi->pitch << 32), termCaps, 2);

    uint32_t pci[7] = { (uint32_t) must_dup(SPAWNER, R_SPAWN | R_DUP, "spawner"),
                        (uint32_t) must_dup(MMIO, R_USE  | R_DUP, "mmio"),
                        (uint32_t) must_dup(DMA,  R_USE  | R_DUP, "dma"),
                        (uint32_t) must_dup(blk,  R_RECV | R_DUP, "block recv"),
                        (uint32_t) must_dup(term, R_SEND | R_DUP, "term send"),
                        (uint32_t) must_dup(net,  R_SEND | R_RECV | R_DUP, "net recv"),
                        (uint32_t) must_dup(MSI, R_USE | R_DUP, "msi pool")};
    spawn("pci", bi->ecam, pci, 7);

    uint32_t fsd[2] = { (uint32_t) must_dup(blk,  R_SEND | R_DUP, "block send"),
                        (uint32_t) must_dup(fsEp, R_RECV | R_DUP, "fs recv") };
    spawn("fsd", 0, fsd, 2);

    uint32_t shell[4] = { must_dup(term, R_SEND | R_DUP, "term send"),
                          must_dup(fsEp, R_SEND | R_DUP, "fs send"),
                          must_dup(SPAWNER, R_SPAWN | R_DUP, "spawner"),
                          must_dup(net,  R_SEND | R_DUP, "net send") };

    gonj_close(blk);
    gonj_close(fsEp);
    gonj_close(term);
    gonj_close(net);

    start_shell(shell, 4);
    return 0;
}
