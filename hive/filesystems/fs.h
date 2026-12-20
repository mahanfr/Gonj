#ifndef FILESYSTEMS_FS_HEADER
#define FILESYSTEMS_FS_HEADER

#include <stdbool.h>
#include <stdint.h>
#include "../block/block.h"

#define FS_NAME_MAX 256

// One file or directory. firstCluster/contiguous are private to the driver
// but must be passed back unchanged to readDir/read.
typedef struct {
    char     name[FS_NAME_MAX];
    uint64_t size;
    uint32_t firstCluster;
    bool     isDir;
    bool     contiguous;
} FsNode;

// Return false to stop the iteration early.
typedef bool (*FsVisit)(const FsNode* node, void* arg);

typedef struct Fs Fs;
struct Fs {
    const char* typeName;
    BlockDev*   dev;
    FsNode      root;
    // false only on error (stopping early through `visit` is not an error)
    bool    (*readDir)(Fs* fs, const FsNode* dir, FsVisit visit, void* arg);
    // bytes read, 0 at EOF, -1 on error
    int64_t (*read)(Fs* fs, const FsNode* file, uint64_t offset, void* buf, uint64_t len);
    void    (*unmount)(Fs* fs);
};

#endif // !FILESYSTEMS_FS_HEADER
