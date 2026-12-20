#ifndef FSPROTO_H
#define FSPROTO_H

// File system server protocol (gonj_call on the server's endpoint).
//
// The client first sends FS_SETBUF with a shared memory capability (the server needs R_USE|R_WRITE).
// That buffer is the mailbox: arguments go in as a NUL-terminated string at offset 0, and the
// answer comes back in the same place. One client per server for now.
//
// Reply: data[0] = status, data[1] = length of the answer in the buffer.
// For status != 0 the buffer holds a one-line error message, ready to print.
//
//   FS_SETBUF  handle = shm, data[0] = buffer size
//   FS_LSBLK   -> text: devices and what they are mounted as
//   FS_MOUNT   buffer: "device [name]"            -> text
//   FS_UMOUNT  buffer: "name"                     -> text
//   FS_MOUNTS  -> text: mounts
//   FS_PWD     -> text: working directory ("" if nothing is mounted)
//   FS_CD      buffer: path                       -> nothing
//   FS_LS      buffer: path ("" = here)           -> text: one line per entry
//   FS_READ    buffer: path, data[0] = offset, data[1] = max bytes
//              -> raw bytes at offset 0 of the buffer, data[1] = how many (0 = end of file)

#define FS_SETBUF 1
#define FS_LSBLK  2
#define FS_MOUNT  3
#define FS_UMOUNT 4
#define FS_MOUNTS 5
#define FS_PWD    6
#define FS_CD     7
#define FS_LS     8
#define FS_READ   9

#define FS_OK       0
#define FS_E_ARG   (-1)
#define FS_E_FAIL  (-2)
#define FS_E_IO    (-3)

#endif
