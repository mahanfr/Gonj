#ifndef FILESYSTEMS_EXFAT_HEADER
#define FILESYSTEMS_EXFAT_HEADER

#include "fs.h"

// Mounts an exFAT volume (read-only). Returns false if dev does not hold one.
bool EXFAT_Mount(BlockDev* dev, Fs** out);

#endif // !FILESYSTEMS_EXFAT_HEADER
