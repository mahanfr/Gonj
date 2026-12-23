// The equivalent of Windows' mainCRTStartup.
#include "../../gonj.h"
#include "../proto/process.h"

#define MAX_ARGS 64

int main(int argc, char** argv);
extern const ProcessParams* __params;
const ProcessParams* __params;

// Splits on blanks; double quotes keep blanks inside one argument.
static int split(char* s, char** argv, int max) {
    int argc = 0;
    while (argc < max) {
        while (*s == ' ' || *s == '\t') s++;
        if (!*s) break;
        char* out = s;
        argv[argc++] = out;
        int quoted = 0;
        while (*s && (quoted || (*s != ' ' && *s != '\t'))) {
            if (*s == '"') quoted = !quoted;
            else *out++ = *s;
            s++;
        }
        if (*s) s++;
        *out = 0;
    }
    return argc;
}

int gonj_main(uint64_t arg) {
    static char line[sizeof(((ProcessParams*) 0)->cmdline)];
    static char* argv[MAX_ARGS + 1];

    __params = (const ProcessParams*) arg;
    memcpy(line, __params->cmdline, sizeof(line) - 1);
    int argc = split(line, argv, MAX_ARGS);
    argv[argc] = NULL;
    return main(argc, argv);            // gonj_start passes this to gonj_exit
}
