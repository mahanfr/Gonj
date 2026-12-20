#include "../gonj.h"
#include "../gonj_ipc.h"

#define SPAWNER 0
#define MMIO    1

int gonj_main(uint64_t arg) {
    int pci = (int) gonj_derive(MMIO, arg, 1 << 20, R_USE | R_DUP);
    uint32_t pcicap = (uint32_t) pci;
    int64_t lister = gonj_spawn_caps(SPAWNER, "pcilist", 0, &pcicap, 1);
    gonj_close(pci);
    gonj_logf("init: pcilist -> %lld", (long long) lister);

    return 0;
}
