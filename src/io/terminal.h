#ifndef IO_TERMINAL_HEADER
#define IO_TERMINAL_HEADER

#include "../common/uefi_data.h"

#define TERM_BUFFER_SIZE 4098
#define STD_OUT 0
#define STD_IN  1

void TerminalShellInit(void);
void TerminalUpdate(void);
void TerminalChar(int buffer, char c);
char* GetStdOutBuffer(void);

#endif // !IO_TERMINAL_HEADER
