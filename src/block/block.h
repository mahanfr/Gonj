#ifndef BLOCK_HEADER
#define BLOCK_HEADER

#include <stdbool.h>
#include <stdint.h>

#define BLOCK_MAX      16
#define BLOCK_NAME_MAX 16

typedef struct BlockDev BlockDev;
typedef bool (*BlockReadFn)(BlockDev* dev, uint64_t lba, uint32_t count, void* buf);

struct BlockDev {
    char        name[BLOCK_NAME_MAX];
    uint32_t    sectorSize;
    uint64_t    sectorCount;
    BlockReadFn read;
    void*       ctx;
    BlockDev*   parent;
    uint64_t    offset;
};

BlockDev* Block_Add(const char* name, uint32_t sectorSize, uint64_t sectorCount, BlockReadFn read, void* ctx);
BlockDev* Block_Find(const char* name);
BlockDev* Block_Get(uint32_t index);
uint32_t  Block_Count(void);

// Reads `count` sectors. buf may be any kernel memory (drivers bounce through DMA memory).
bool Block_Read(BlockDev* dev, uint64_t lba, uint32_t count, void* buf);

// Looks for an MBR or GPT on a disk and registers "<disk>p<N>" for every partition.
void Block_ScanPartitions(BlockDev* disk);

#endif // !BLOCK_HEADER
