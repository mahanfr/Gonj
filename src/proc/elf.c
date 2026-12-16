#include "elf.h"
#include <stdbool.h>
#include "uservm.h"
#include "../memory.h"
#include "../paging/page_table_manager.h"
#include "../utils/bytes.h"

#define ET_EXEC     2
#define EM_X86_64   62
#define PT_LOAD     1
#define PF_X        1
#define PF_W        2
#define PHDR_BYTES  56
#define EHDR_BYTES  64
#define MAX_PHNUM   16
// 16 MiB per program image
#define MAX_PAGES   4096

const char* ELF_Load(AddressSpace* as, const void* image, uint64_t size, uint64_t* entry) {
    const uint8_t* f = (const uint8_t*) image;
    if (!f || size < EHDR_BYTES)                         return "file too small";
    if (f[0] != 0x7F || f[1] != 'E' || f[2] != 'L' || f[3] != 'F') return "not an ELF file";
    if (f[4] != 2 || f[5] != 1)                          return "not 64-bit little-endian";
    if (Le16(f + 16) != ET_EXEC)                         return "not a static executable (ET_EXEC)";
    if (Le16(f + 18) != EM_X86_64)                       return "not x86-64";

    uint64_t e_entry = Le64(f + 24);
    uint64_t e_phoff = Le64(f + 32);
    uint32_t phentsize = Le16(f + 54);
    uint32_t phnum     = Le16(f + 56);
    if (phentsize != PHDR_BYTES || phnum == 0 || phnum > MAX_PHNUM) return "bad program header table";
    if (e_phoff > size || (uint64_t) phnum * PHDR_BYTES > size - e_phoff) return "program headers outside the file";

    uint64_t totalPages = 0;
    bool entryOk = false;

    for (uint32_t i = 0; i < phnum; i++) {
        const uint8_t* ph = f + e_phoff + (uint64_t) i * PHDR_BYTES;
        if (Le32(ph) != PT_LOAD) continue;

        uint32_t flags  = Le32(ph + 4);
        uint64_t offset = Le64(ph + 8);
        uint64_t vaddr  = Le64(ph + 16);
        uint64_t filesz = Le64(ph + 32);
        uint64_t memsz  = Le64(ph + 40);

        if (memsz == 0)                                  continue;
        if (filesz > memsz)                              return "segment file size exceeds memory size";
        if (offset > size || filesz > size - offset)     return "segment data outside the file";
        if (vaddr & (MEM_FRAME_SIZE - 1))                return "segment address not page aligned";
        if (vaddr < UVM_IMAGE_BASE || vaddr >= UVM_IMAGE_END || memsz > UVM_IMAGE_END - vaddr)
            return "segment outside the user image range";
        if ((flags & PF_W) && (flags & PF_X))            return "segment is both writable and executable";

        uint64_t pages = (memsz + MEM_FRAME_SIZE - 1) / MEM_FRAME_SIZE;
        totalPages += pages;
        if (totalPages > MAX_PAGES)                      return "program image too large";

        uint32_t mapFlags = ((flags & PF_W) ? VMM_WRITE : 0) | ((flags & PF_X) ? VMM_EXEC : 0);
        if (!AS_AllocPages(as, vaddr, pages, mapFlags))  return "cannot map segment (overlap or out of memory)";
        if (filesz && !AS_CopyTo(as, vaddr, f + offset, filesz)) return "cannot copy segment data";

        if ((flags & PF_X) && e_entry >= vaddr && e_entry < vaddr + memsz) entryOk = true;
    }

    if (!entryOk) return "entry point is not inside an executable segment";
    *entry = e_entry;
    return NULL;
}
