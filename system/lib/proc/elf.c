#include "elf.h"
#include <stdbool.h>
#include "../../gonj_ipc.h"

#define ET_EXEC     2
#define EM_X86_64   62
#define PT_LOAD     1
#define PF_X        1
#define PF_W        2
#define PHDR_BYTES  56
#define EHDR_BYTES  64
#define MAX_PHNUM   16

static const char* load(int proc, const uint8_t* f, uint64_t size, uint64_t* entry) {
    if (size < EHDR_BYTES)                        return "file too small";
    if (memcmp(f, "\x7F" "ELF", 4) != 0)          return "not an ELF file";
    if (f[4] != 2 || f[5] != 1)                   return "not 64-bit little-endian";
    if (gonj_le16(f + 16) != ET_EXEC)             return "not a static executable";
    if (gonj_le16(f + 18) != EM_X86_64)           return "not x86-64";

    *entry = gonj_le64(f + 24);
    uint64_t phoff = gonj_le64(f + 32);
    uint32_t phentsize = gonj_le16(f + 54), phnum = gonj_le16(f + 56);
    if (phentsize != PHDR_BYTES || phnum == 0 || phnum > MAX_PHNUM) return "bad program header table";
    if (phoff > size || (uint64_t) phnum * PHDR_BYTES > size - phoff) return "program headers outside the file";

    bool entryOk = false;
    for (uint32_t i = 0; i < phnum; i++) {
        const uint8_t* ph = f + phoff + (uint64_t) i * PHDR_BYTES;
        if (gonj_le32(ph) != PT_LOAD) continue;

        uint32_t flags  = gonj_le32(ph + 4);
        uint64_t offset = gonj_le64(ph + 8);
        uint64_t vaddr  = gonj_le64(ph + 16);
        uint64_t filesz = gonj_le64(ph + 32);
        uint64_t memsz  = gonj_le64(ph + 40);
        if (memsz == 0) continue;
        if (filesz > memsz || offset > size || filesz > size - offset) return "bad segment size";

        uint32_t prot = ((flags & PF_W) ? MAP_WRITE : 0) | ((flags & PF_X) ? MAP_EXEC : 0);
        if (gonj_proc_load(proc, vaddr, memsz, f + offset, filesz, prot) < 0)
            return "kernel refused a segment";
        if ((flags & PF_X) && *entry >= vaddr && *entry - vaddr < memsz) entryOk = true;
    }
    return entryOk ? NULL : "entry point is not in an executable segment";
}

int64_t elf_spawn_block(int spawner, const char* name, const void* image, uint64_t size,
                        const void* block, uint64_t blockSize, uint64_t blockVa,
                        uint64_t arg, const uint32_t* caps, uint64_t ncaps, const char** why) {
    int64_t proc = gonj_proc_create(spawner, name);
    if (proc < 0) { *why = "cannot create process"; return proc; }

    uint64_t entry = 0;
    *why = load((int) proc, image, size, &entry);
    if (!*why && block) {
        if (gonj_proc_load((int) proc, blockVa, blockSize, block, blockSize, 0) < 0)
            *why = "cannot pass parameters";
        arg = blockVa;
    }
    int64_t err = *why ? -4 : gonj_proc_start((int) proc, entry, arg, caps, ncaps);
    if (err < 0) {
        if (!*why) *why = "cannot start process";
        gonj_close((int) proc);
        return err;
    }
    return proc;
}

int64_t elf_spawn(int spawner, const char* name, const void* image, uint64_t size,
                  uint64_t arg, const uint32_t* caps, uint64_t ncaps, const char** why) {
    return elf_spawn_block(spawner, name, image, size, NULL, 0, 0, arg, caps, ncaps, why);
}

