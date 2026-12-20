#ifndef VFS_HEADER
#define VFS_HEADER

#include <stdbool.h>
#include <stddef.h>
#include "../block/block.h"
#include "../filesystems/fs.h"

#define VFS_MAX_MOUNTS 4
#define VFS_NAME_MAX   15
#define VFS_PATH_MAX   512

typedef enum {
    VFS_OK = 0,
    VFS_ERR_NAME,
    VFS_ERR_IN_USE,
    VFS_ERR_FULL,
    VFS_ERR_NO_FS,
    VFS_ERR_NOT_FOUND,
} VFSStatus;

typedef struct {
    const char* name;
    const char* fsType;
    const char* dev;
} VFSMountInfo;

// Probes exFAT, then FAT, and mounts the device under `name` ("name:/...").
VFSStatus   VFS_Mount(BlockDev* dev, const char* name);
VFSStatus   VFS_Unmount(const char* name);
const char* VFS_StatusString(VFSStatus st);
// false for an empty slot
bool        VFS_GetMount(uint32_t slot, VFSMountInfo* out);
// NULL if not mounted
const char* VFS_MountNameFor(const BlockDev* dev);

// Builds an absolute "name:/a/b" path from `path` (absolute, "name:..." or relative to cwd),
// resolving "." and "..".
bool VFS_Normalize(const char* cwd, const char* path, char* out, size_t cap);

// Resolves an absolute path produced by VFS_Normalize.
bool VFS_Lookup(const char* absPath, Fs** fsOut, FsNode* nodeOut);

#endif // !VFS_HEADER

