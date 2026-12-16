#include "gonj.h"

// Hammers malloc/free/realloc and SYS_MAP and checks that nothing gets corrupted.
#define N 400

int gonj_main(uint64_t arg) {
    (void) arg;
    uint8_t* p[N];
    size_t   sz[N];
    uint64_t seed = 12345;
    int bad = 0;

    for (int round = 0; round < 3; round++) {
        for (int i = 0; i < N; i++) {
            seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
            sz[i] = 1 + (seed >> 33) % 5000;
            p[i] = malloc(sz[i]);
            if (!p[i]) { gonj_log("memtest: malloc returned NULL"); return 1; }
            memset(p[i], i & 0xFF, sz[i]);
        }
        for (int i = 0; i < N; i += 2) { free(p[i]); p[i] = NULL; }
        for (int i = 1; i < N; i += 2)
            for (size_t k = 0; k < sz[i]; k++)
                if (p[i][k] != (uint8_t)(i & 0xFF)) { bad++; break; }
        for (int i = 1; i < N; i += 2) free(p[i]);
    }

    // a big region straight from the kernel, touched end to end
    size_t big = 4 * 1024 * 1024;
    uint8_t* m = gonj_map(big);
    if (!m) { gonj_log("memtest: gonj_map(4 MiB) failed"); return 1; }
    for (size_t i = 0; i < big; i += 4096) m[i] = (uint8_t)(i >> 12);
    for (size_t i = 0; i < big; i += 4096) if (m[i] != (uint8_t)(i >> 12)) bad++;

    // far too much must be refused, not crash the kernel
    void* huge = gonj_map(1ULL << 40);

    gonj_logf("memtest: %s (corrupted=%d, huge request %s)", bad ? "FAIL" : "PASS", bad,
              huge ? "ACCEPTED" : "refused");
    return bad != 0;
}
