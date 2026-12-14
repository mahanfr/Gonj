#ifndef PROC_DEMO_HEADER
#define PROC_DEMO_HEADER

// Starts eight tiny user programs: two sleepers that log, a CPU hog, a crasher, a short-lived one one that passes bad pointers to a syscall, and two that check their SSE/GPR state survives preemption.
void Demo_Start(void);

#endif // !PROC_DEMO_HEADER
