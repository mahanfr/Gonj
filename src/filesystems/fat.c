#include "fat.h"
#include <stdint.h>
#include "../memory/heap.h"

// Returns whether the sector size in the FAT BPB is one of the values
// the specification allows.
static bool checkValidSectorBytes(uint16_t nbps) {
    switch (nbps) {
        case 512: case 1024: case 2048: case 4096: return 1; break;
        default: return 0;
    }
}

// Validates the BPB/EBPB fields of a FAT boot sector and, if they look
// like FAT16, returns a heap-allocated copy of the parsed structures.
FAT16* FAT_ParseFat16(uint8_t* buffer) {
    FAT_Bpb* bpb = (FAT_Bpb*) buffer;
    if (bpb->jmpToCode[0] != 0xEB || bpb->jmpToCode[2] != 0x90) return 0;

    // check if FAT format is FAT12
    if (bpb->numBytesPerSector < 4085) return 0;

    FAT_Ebpb16* ebpb = (FAT_Ebpb16*) (buffer + sizeof(FAT_Bpb));
    if (ebpb->signature != 0x28 || ebpb->signature != 0x29) return 0;
    if (ebpb->bpSignature != 0xAA55) return 0;

    FAT16* fat16 = MEM_Malloc(sizeof(FAT16));
    fat16->bpb = *bpb;
    fat16->ebpb = *ebpb;
    return fat16;
}
