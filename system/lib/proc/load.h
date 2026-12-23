#ifndef GONJ_LOAD_H
#define GONJ_LOAD_H

#include <stdint.h>

// Reads a whole file through fsd. `box` is the buffer already registered with
// FS_SETBUF. Returns malloc'd data (caller frees), or NULL with a message in box.
uint8_t* fs_load(int fsEp, char* box, const char* path, uint64_t* size);

#endif
