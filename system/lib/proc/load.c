#include "load.h"
#include "../../gonj_ipc.h"
#include "../proto/fs.h"

#define CHUNK    (32 * 1024)
#define MAX_FILE (16 * 1024 * 1024)

uint8_t* fs_load(int fsEp, char* box, const char* path, uint64_t* size) {
    size_t cap = 2 * CHUNK, n = 0, plen = strlen(path);
    uint8_t* data = malloc(cap);
    const char* why = "load: path too long\n";
    if (plen >= 512) goto fail;
    why = "load: out of memory\n";
    if (!data) goto fail;

    for (;;) {
        memcpy(box, path, plen + 1);    // each reply overwrites the path
        gonj_msg m = { .label = FS_READ, .data = { n, CHUNK }, .handle = HANDLE_NONE };
        why = "load: file system server unavailable\n";
        if (gonj_call(fsEp, &m) < 0) goto fail;
        if ((int64_t) m.data[0] != FS_OK) { free(data); return NULL; }   // box has fsd's message

        uint64_t got = m.data[1];
        if (got == 0) break;
        why = "load: file too big or out of memory\n";
        if (got > CHUNK) goto fail;
        if (n + got > cap) {
            if (cap >= MAX_FILE) goto fail;
            uint8_t* bigger = realloc(data, cap * 2);
            if (!bigger) goto fail;
            data = bigger;
            cap *= 2;
        }
        memcpy(data + n, box, got);
        n += got;
    }
    *size = n;
    return data;

fail:
    free(data);
    str_copy(box, why, 64);
    return NULL;
}
