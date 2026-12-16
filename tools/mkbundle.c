#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void put32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static void put64(uint8_t* p, uint64_t v) { for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i)); }

int main(int argc, char** argv) {
    if (argc < 3) { fprintf(stderr, "usage: %s out.bin name=path ...\n", argv[0]); return 1; }
    int count = argc - 2;
    size_t tableEnd = 16 + (size_t) count * 48;
    size_t total = (tableEnd + 15) & ~(size_t) 15;

    uint8_t** data = calloc((size_t) count, sizeof(*data));
    size_t* len = calloc((size_t) count, sizeof(*len));
    size_t* off = calloc((size_t) count, sizeof(*off));
    char (*name)[32] = calloc((size_t) count, 32);

    for (int i = 0; i < count; i++) {
        char* arg = argv[i + 2];
        char* eq = strchr(arg, '=');
        if (!eq || eq == arg || (size_t)(eq - arg) > 31) { fprintf(stderr, "bad argument '%s' (name=path, name <= 31 chars)\n", arg); return 1; }
        memcpy(name[i], arg, (size_t)(eq - arg));
        FILE* f = fopen(eq + 1, "rb");
        if (!f) { perror(eq + 1); return 1; }
        fseek(f, 0, SEEK_END); len[i] = (size_t) ftell(f); fseek(f, 0, SEEK_SET);
        data[i] = malloc(len[i] ? len[i] : 1);
        if (fread(data[i], 1, len[i], f) != len[i]) { perror("read"); return 1; }
        fclose(f);
        off[i] = total;
        total += (len[i] + 15) & ~(size_t) 15;
    }

    uint8_t* out = calloc(1, total);
    memcpy(out, "GONJBNDL", 8);
    put32(out + 8, 1);
    put32(out + 12, (uint32_t) count);
    for (int i = 0; i < count; i++) {
        uint8_t* e = out + 16 + (size_t) i * 48;
        memcpy(e, name[i], 32);
        put64(e + 32, off[i]);
        put64(e + 40, len[i]);
        memcpy(out + off[i], data[i], len[i]);
    }
    FILE* o = fopen(argv[1], "wb");
    if (!o || fwrite(out, 1, total, o) != total) { perror(argv[1]); return 1; }
    fclose(o);
    printf("%s: %d programs, %zu bytes\n", argv[1], count, total);
    return 0;
}
