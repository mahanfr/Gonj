#ifndef IPC_TYPES_HEADER
#define IPC_TYPES_HEADER

#include <stdint.h>

#define CAP_SLOTS      32
#define HANDLE_NONE    0xFFFFFFFFu
// label of a kernel notification, users can't send it
#define MSG_NOTIFY     (~0ULL)

typedef enum {
    CAP_NONE = 0,
    CAP_ENDPOINT,
    CAP_PROCESS,
    CAP_REPLY,
    CAP_SPAWNER,
    CAP_MMIO,
    CAP_IOPORT,
    CAP_IRQ,
    CAP_DMA,
    CAP_MEM,
    CAP_CONSOLE,
} CapType;

// send, call, notify
#define R_SEND   (1u << 0)
#define R_RECV   (1u << 1)
// copy it or pass it to someone else
#define R_DUP    (1u << 2)
#define R_KILL   (1u << 3)
#define R_WATCH  (1u << 4)
#define R_SPAWN  (1u << 5)
// use a hardware resource (map, in/out, bind, alloc)
#define R_USE    (1u << 6)
// MEM: map it writable
#define R_WRITE  (1u << 7)

typedef struct Endpoint Endpoint;
typedef struct ShmObj   ShmObj;

// Hardware capabilities describe a range:
//   MMIO   physical base, size in bytes
//   IOPORT first port, number of ports
//   IRQ    id 0: first GSI, number of GSIs.  id 1: MSI pool, size = max vectors
//   DMA    base = highest physical address allowed (0 = no limit), size = page quota
typedef struct {
    uint8_t   type;
    uint8_t   rights;
    // PROCESS: pid. REPLY: caller tid
    uint32_t  id;
    // REPLY: which call of that thread
    uint32_t  seq;
    union {
        // ENDPOINT only
        Endpoint* ep;
        // MEM (size = bytes)
        ShmObj*   shm;
    };
    uint64_t  base, size;
} Cap;

// One mapping of a shared memory object in a process.
typedef struct {
    uint64_t va;
    uint64_t pages;
    ShmObj* obj;
} ShmMap;

#define SHM_MAPS 8

typedef struct {
    uint64_t label;
    uint64_t data[4];
    // optional capability to pass along
    uint32_t handle;
    // filled by the kernel when the sender used CALL
    uint32_t reply;
} IpcMsg;

_Static_assert(sizeof(IpcMsg) == 48, "IpcMsg layout");

#endif
