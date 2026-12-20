#include "gonj.h"
#include "gonj_ipc.h"
#include <stdint.h>

#define SPAWNER 0
#define MMIO    1
#define DMA     5

// init wires the system together; it is the only process that holds the root capabilities.
//   pci    gets: spawner, MMIO, DMA, receive side of the block endpoint. It starts ahci.
//   blktest gets: send side of the block endpoint.
// arg = physical address of the PCI config space (ECAM), found by the kernel in ACPI.
int gonj_main(uint64_t arg) {
    int blk = (int) gonj_ep_create();
    if (blk < 0) { gonj_logf("init: ep_create failed (%d)", blk); return 1; }

    int64_t sp   = gonj_dup(SPAWNER, R_SPAWN | R_DUP);
    int64_t mmio = gonj_dup(MMIO, R_USE | R_DUP);
    int64_t dma  = gonj_dup(DMA, R_USE | R_DUP);
    int64_t recv = gonj_dup(blk, R_RECV | R_DUP);
    if (sp < 0 || mmio < 0 || dma < 0 || recv < 0) {
        gonj_logf("init: dup failed %lld %lld %lld %lld", (long long) sp, (long long) mmio, (long long) dma, (long long) recv);
        return 1;
    }
    uint32_t pciCaps[4] = { (uint32_t) sp, (uint32_t) mmio, (uint32_t) dma, (uint32_t) recv };
    int64_t pci = gonj_spawn_caps(SPAWNER, "pci", arg, pciCaps, 4);
    gonj_logf("init: pci -> %lld", (long long) pci);
    for (int i = 0; i < 4; i++) gonj_close((int) pciCaps[i]);

    // from here on a dead driver is visible to the client as an error, not a hang
    int64_t client = gonj_dup(blk, R_SEND | R_DUP);
    gonj_close(blk);
    uint32_t testCaps[1] = { (uint32_t) client };
    int64_t test = gonj_spawn_caps(SPAWNER, "blktest", 0, testCaps, 1);
    gonj_logf("init: blktest -> %lld", (long long) test);
    gonj_close((int) client);
    return 0;
}
