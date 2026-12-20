#ifndef BLOCKPROTO_H
#define BLOCKPROTO_H

// Block device protocol, spoken over the driver's endpoint with gonj_call().
// Every reply has data[0] = status: 0 is success, negative is an error.
//
//   BLK_SETBUF  handle = shared memory capability (the driver needs R_USE|R_WRITE)
//               data[0] = size of the buffer in bytes
//   BLK_INFO    -> data[1] = sector count, data[2] = sector size
//   BLK_READ    data[0] = first sector, data[1] = count, data[2] = byte offset in the buffer
//
// The driver serves ONE client for now (the last one to send SETBUF wins). Per-client
// endpoints are the proper fix once something needs two clients.

#define BLK_SETBUF 1
#define BLK_INFO   2
#define BLK_READ   3

#define BLK_OK       0
#define BLK_E_ARG   (-1)
#define BLK_E_RANGE (-2)
#define BLK_E_IO    (-3)

#endif
