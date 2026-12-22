#ifndef GONJ_CONSOLE_H
#define GONJ_CONSOLE_H

#include "gonj.h"

// Temporary console access (see src/ipc/console.h in the kernel).
// write: bytes written or negative. \n \b \t work, \f clears the screen.
int64_t gonj_console_write(int con, const char* s, size_t len);
// 0 = no key, else 0x10000 | char << 8 | modifiers
int64_t gonj_console_read(int con);
// columns << 16 | rows
int64_t gonj_console_info(int con);

#define KEYMOD_CTRL 0x11
#define KEYMOD_ALT  0x44
#define KEYMOD_GUI  0x88

#endif
