#ifndef FILESYSTEMS_FAT32_HEADER
#define FILESYSTEMS_FAT32_HEADER

#include "fs.h"

// Mounts a FAT12/16/32 volume (read-only). Returns false if dev does not hold one.
bool FAT_Mount(BlockDev* dev, Fs** out);

#endif
