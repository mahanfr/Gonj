#ifndef IOPROTO_H
#define IOPROTO_H

// Byte stream protocol: anything usable as stdin/stdout/stderr speaks it.
// Bytes travel inside the message, so there is no per-client buffer and a
// handle can be inherited by any number of processes.
//   IO_WRITE  data[0] = count (<= IO_CHUNK), data[1..3] = bytes  -> data[0] = count
//   IO_READ   data[0] = max -> data[0] = count (0 = end of file), data[1..3] = bytes
// A negative data[0] in a reply is an error.
#define IO_WRITE 16
#define IO_READ  17
#define IO_CHUNK 24
#define IO_INTERRUPTED (-2)

#endif
