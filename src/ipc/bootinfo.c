#include "bootinfo.h"
#include "ipc.h"
#include "../memory.h"
#include "../paging/address_space.h"

void Boot_GrantInfo(Process* init, const UEFIBootData* boot, uint64_t ecam) {
    BootInfo info;
    MEM_Set(&info, 0, sizeof(info));
    info.ecam   = ecam;
    info.fbBase = (uint64_t) boot->frameBuffer->baseAddress;
    info.fbSize = boot->frameBuffer->bufferSize;
    info.width  = boot->frameBuffer->width;
    info.height = boot->frameBuffer->height;
    info.pitch  = boot->frameBuffer->pixelPerScanLine;

    // read-only for ring 3; AS_CopyTo ignores that because it writes through the frame
    if (!AS_AllocPages(init->as, BOOTINFO_VA, 1, 0) || !AS_CopyTo(init->as, BOOTINFO_VA, &info, sizeof(info)))
        return;

    // id 1 = framebuffer: mapped write-through instead of uncached (see hw.c)
    Cap fb = { .type = CAP_MMIO, .rights = R_USE | R_DUP, .id = 1, .base = info.fbBase, .size = info.fbSize };
    (void) Ipc_CapInstall(init, fb);
}
