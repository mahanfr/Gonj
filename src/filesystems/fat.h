#ifndef FILESYSTEMS_FAT32_HEADER
#define FILESYSTEMS_FAT32_HEADER

#include <stdbool.h>
#include <stdint.h>
typedef struct {
    uint8_t jmpToCode[3];
    uint8_t OEMIdentifier[8];
    uint16_t numBytesPerSector;
    uint8_t sectorsPerCluster;
    uint16_t numReservedSectors;
    uint8_t numFileAlocationTables;
    uint16_t numRootDirEntries;
    uint16_t numLogicalSectors;
    uint8_t mediaDescriptorType;
    uint16_t numSectorsPerFat;
    uint16_t numSectorsPerTrack;
    uint16_t numHeads;
    uint32_t numHiddenSectors;
    uint32_t largeSectorCount;
} __attribute__((packed)) FAT_Bpb;

typedef struct {
    uint8_t driveNumber;
    uint8_t resv;
    uint8_t signature;
    uint32_t volumeID;
    uint8_t volumeLable[11];
    uint8_t systemIdentString[8];
    uint8_t bootCode[448];
    uint16_t bpSignature;
} __attribute__((packed)) FAT_Ebpb16;

typedef struct {
    uint32_t sectorsPerFat;
    uint16_t flags;
    uint16_t versionNumber;
    uint32_t clusterNumRootDir;
    uint16_t sectorNumFSInfo;
    uint16_t sectorBackupBootSector;
    uint8_t resv0[12];
    uint8_t driveNumber;
    uint8_t resv1;
    uint8_t signature;
    uint32_t volumeID;
    uint8_t volumeLable[11];
    uint8_t systemIdentString[8];
    uint8_t bootCode[440];
    uint16_t bpSignature;
} __attribute__((packed)) FAT_Ebpb32;

typedef struct {
    uint32_t leadSignature;
    uint8_t resv[480];
    uint32_t signature;
    uint32_t lastFreeClusterCount;
    uint32_t clusterNumAvaiable;
    uint8_t resv2[12];
    uint32_t trailSignature;
} __attribute__((packed)) FAT32_FsInfo;

typedef struct {
    uint8_t  jmpToCode[3];
    uint8_t  OEMIdentifier[8];
    uint8_t  resv[53];
    uint64_t partitionOffset;
    uint64_t volumeLength;
    uint32_t fatOffset;
    uint32_t fatlenght;
    uint32_t clusterHeapOffset;
    uint32_t clusterCount;
    uint32_t rootDirCluster;
    uint32_t partitionSerialNumber;
    uint16_t fileSystemRevision;
    uint16_t flags;
    uint8_t  sectorShift;
    uint8_t  clusterShift;
    uint8_t  fatsNumber;
    uint8_t  driveSelect;
    uint8_t  usagePercent;
    uint8_t  resv2[7];
} __attribute__((packed)) ExFAT;

typedef struct {
    FAT_Bpb bpb;
    FAT_Ebpb32 ebpb;
} FAT32;

typedef struct {
    FAT_Bpb bpb;
    FAT_Ebpb16 ebpb;
} FAT16;

typedef struct {
    FAT_Bpb bpb;
    FAT_Ebpb16 ebpb;
} FAT12;

typedef enum {
    FAT_TYPE_F32,
    FAT_TYPE_F16,
    FAT_TYPE_F12,
} FAT_TYPE;

typedef union {
    FAT32 F32;
    FAT16 F16;
    FAT12 F12;
} FAT_Union;

typedef struct {
    FAT_Union un;
    FAT_TYPE type;
} FAT;

FAT*   FAT_ParseFat  (uint8_t* buffer);
FAT32* FAT_ParseFat32(uint8_t* buffer);
FAT16* FAT_ParseFat16(uint8_t* buffer);
FAT16* FAT_ParseFat12(uint8_t* buffer);

#endif
