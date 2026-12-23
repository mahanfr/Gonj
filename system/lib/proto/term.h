#ifndef TERMPROTO_H
#define TERMPROTO_H

// Terminal server protocol. The terminal owns the screen and the keyboard queue.
// Replies: data[0] = status (0 = ok), data[1] = value.
//
//   TERM_SETBUF   handle = shared memory (the server needs R_USE|R_WRITE), data[0] = size
//   TERM_WRITE    data[0] = number of bytes at offset 0 of the buffer. \n \b \t as usual, \f clears the screen
//   TERM_READKEY  blocks until a key is available. data[1] = 0x10000 | char << 8 | modifiers
//   TERM_INFO     data[1] = columns << 16 | rows usable for text
//   TERM_KEY      sent (not called) by the keyboard driver: data[0] = char << 8 | modifiers
//
// One writer/reader (the shell) for now, any number of key producers.

#define TERM_SETBUF  1
#define TERM_WRITE   2
#define TERM_READKEY 3
#define TERM_INFO    4
#define TERM_KEY     5
#define TERM_SETINTR 6

#define TERM_OK       0
#define TERM_E_ARG   (-1)
#define TERM_E_BUSY  (-2)

#define KEY_VALID 0x10000
#define KEYMOD_CTRL 0x11
#define KEYMOD_ALT  0x44
#define KEYMOD_GUI  0x88

#endif
