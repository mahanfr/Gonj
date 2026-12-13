#ifndef PROC_USERTEST_HEADER
#define PROC_USERTEST_HEADER

typedef enum {
    // spins in ring 3 forever: timer interrupts must keep working
    USERTEST_LOOP,
    // executes HLT in ring 3  -> #GP, panic screen must show CS: 23
    USERTEST_GPF,
    // reads kernel memory     -> #PF with error 5 (user, protection violation)
    USERTEST_PF,
} UserTest;

// Builds an address space, maps a code page and a stack, and enters ring 3. Never returns.
void UserTest_Run(UserTest which) __attribute__((noreturn));

#endif // !PROC_USERTEST_HEADER
