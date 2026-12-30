#ifndef PROCPROTO_H
#define PROCPROTO_H

#include <stdint.h>

// Like Windows' RTL_USER_PROCESS_PARAMETERS: the parent writes this read-only
// block into the child and passes its address as the start argument.
#define PARAMS_VA ((1ULL << 39) + 0x3FF00000ULL)

typedef struct {
    // handles in the CHILD, HANDLE_NONE if absent
    uint32_t stdIn, stdOut, stdErr, fs, net;
    char     cwd[256];
    // one string;
    char     cmdline[1024];
} ProcessParams;

#endif
