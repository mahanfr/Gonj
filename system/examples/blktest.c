#include "gonj_ipc.h"
#include "blockproto.h"

// Handle 0: send side of the block endpoint.
#define H_BLK 0
#define BUF_BYTES 65536

static int64_t blk(gonj_msg* m, uint64_t label, uint64_t a, uint64_t b, uint64_t c, uint32_t handle) {
    *m = (gonj_msg){ .label = label, .data = { a, b, c }, .handle = handle };
    int64_t r = gonj_call(H_BLK, m);
    return r < 0 ? r : (int64_t) m->data[0];
}

int gonj_main(uint64_t arg) {
    (void) arg;
    int shm = (int) gonj_shm_create(BUF_BYTES);
    uint8_t* buf = gonj_shm_map(shm);
    if (shm < 0 || !buf) { gonj_log("blktest: no shared memory"); return 1; }

    gonj_msg m;
    gonj_logf("blktest: SETBUF -> %lld", (long long) blk(&m, BLK_SETBUF, BUF_BYTES, 0, 0, (uint32_t) shm));
    gonj_logf("blktest: INFO -> %lld, %llu sectors of %llu bytes", (long long) blk(&m, BLK_INFO, 0, 0, 0, HANDLE_NONE),
              (unsigned long long) m.data[1], (unsigned long long) m.data[2]);
    uint64_t sectors = m.data[1];

    gonj_logf("blktest: READ sector 0 -> %lld", (long long) blk(&m, BLK_READ, 0, 1, 0, HANDLE_NONE));
    gonj_logf("blktest: bytes %02x %02x %02x ... signature %02x%02x", buf[0], buf[1], buf[2], buf[511], buf[510]);

    gonj_logf("blktest: READ last sector -> %lld", (long long) blk(&m, BLK_READ, sectors - 1, 1, 512, HANDLE_NONE));
    gonj_logf("blktest: READ 128 sectors -> %lld", (long long) blk(&m, BLK_READ, 0, 128, 0, HANDLE_NONE));
    gonj_logf("blktest: READ past the end -> %lld (expect %d)", (long long) blk(&m, BLK_READ, sectors, 1, 0, HANDLE_NONE), BLK_E_RANGE);
    gonj_logf("blktest: READ 129 sectors into 64 KiB -> %lld (expect %d)", (long long) blk(&m, BLK_READ, 0, 129, 0, HANDLE_NONE), BLK_E_ARG);
    return 0;
}
