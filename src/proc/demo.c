#include "demo.h"
#include <stdint.h>
#include "../graphics/terminal.h"
#include "../sched/sched.h"

extern const uint8_t DemoA[],     DemoAEnd[];
extern const uint8_t DemoB[],     DemoBEnd[];
extern const uint8_t DemoHog[],   DemoHogEnd[];
extern const uint8_t DemoCrash[], DemoCrashEnd[];
extern const uint8_t DemoShort[], DemoShortEnd[];
extern const uint8_t DemoBad[],   DemoBadEnd[];
extern const uint8_t DemoSse[],   DemoSseEnd[];

static void Spawn(const char* name, const uint8_t* start, const uint8_t* end) {
    if (!Proc_SpawnFlat(name, start, (uint64_t)(end - start))) print("demo: cannot start %s\n", name);
}

void Demo_Start(void) {
    Spawn("ticker-a", DemoA,     DemoAEnd);
    Spawn("ticker-b", DemoB,     DemoBEnd);
    Spawn("hog",      DemoHog,   DemoHogEnd);
    Spawn("crasher",  DemoCrash, DemoCrashEnd);
    Spawn("short",    DemoShort, DemoShortEnd);
    Spawn("badptr",   DemoBad,   DemoBadEnd);
    Spawn("sse-1",    DemoSse,   DemoSseEnd);
    Spawn("sse-2",    DemoSse,   DemoSseEnd);
}
