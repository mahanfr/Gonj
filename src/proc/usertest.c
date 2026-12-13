#include "usertest.h"
#include <stdint.h>
#include "../cpu/usermode.h"
#include "../graphics/terminal.h"
#include "../paging/address_space.h"
#include "../paging/page_table_manager.h"
#include "../panic.h"

extern const uint8_t UserTestLoop[], UserTestLoopEnd[];
extern const uint8_t UserTestGpf[],  UserTestGpfEnd[];
extern const uint8_t UserTestPf[],   UserTestPfEnd[];

#define USER_CODE        AS_USER_BASE
#define USER_STACK_PAGES 4
#define USER_STACK_BASE  (AS_USER_BASE + 0x100000)

void UserTest_Run(UserTest which) {
    const uint8_t *start, *end;
    switch (which) {
        case USERTEST_GPF: start = UserTestGpf;  end = UserTestGpfEnd;  break;
        case USERTEST_PF:  start = UserTestPf;   end = UserTestPfEnd;   break;
        default:           start = UserTestLoop; end = UserTestLoopEnd; break;
    }

    AddressSpace* as = AS_Create();
    if (!as) Panic("usertest: AS_Create failed");
    if (!AS_AllocPages(as, USER_CODE, 1, VMM_EXEC)) Panic("usertest: cannot map user code");
    if (!AS_AllocPages(as, USER_STACK_BASE, USER_STACK_PAGES, VMM_WRITE)) Panic("usertest: cannot map user stack");
    if (!AS_CopyTo(as, USER_CODE, start, (uint64_t)(end - start))) Panic("usertest: cannot copy user code");

    print("Entering ring 3 at %llX (test %d)\n", (unsigned long long) USER_CODE, (int) which);
    AS_Switch(as);
    UserMode_Enter(USER_CODE, USER_STACK_BASE + USER_STACK_PAGES * 4096ULL);
}
