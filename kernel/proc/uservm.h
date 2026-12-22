#ifndef PROC_USERVM_HEADER
#define PROC_USERVM_HEADER

#include "../paging/address_space.h"

// Layout of a user address space (inside [AS_USER_BASE, AS_USER_END)):
//   image   AS_USER_BASE .. +1 GiB      ELF segments (programs are linked at AS_USER_BASE)
//   mmap    AS_USER_BASE + 4 GiB ..     SYS_MAP allocations, growing up, one guard page between them
//   stack   top at AS_USER_END - 64 KiB, UVM_STACK_PAGES pages, grows down
#define UVM_IMAGE_BASE     AS_USER_BASE
#define UVM_IMAGE_END      (AS_USER_BASE + 0x40000000ULL)
#define UVM_MMAP_BASE      (AS_USER_BASE + 0x100000000ULL)
#define UVM_STACK_TOP      (AS_USER_END - 0x10000ULL)
#define UVM_STACK_PAGES    64
#define UVM_MAX_MAP_PAGES  16384            // 64 MiB of SYS_MAP memory per process

#endif // !PROC_USERVM_HEADER
