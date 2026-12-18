#ifndef IPC_TYPES_HEADER
#define IPC_TYPES_HEADER

#include <stdint.h>

#define CAP_SLOTS      32
#define HANDLE_NONE    0xFFFFFFFFu
// label of a kernel notification, users can't send it
#define MSG_NOTIFY     (~0ULL)

typedef enum { CAP_NONE = 0, CAP_ENDPOINT, CAP_PROCESS, CAP_REPLY, CAP_SPAWNER } CapType;

// send, call, notify
#define R_SEND   (1u << 0)
#define R_RECV   (1u << 1)
// copy it or pass it to someone else
#define R_DUP    (1u << 2)
#define R_KILL   (1u << 3)
#define R_WATCH  (1u << 4)
#define R_SPAWN  (1u << 5)

typedef struct Endpoint Endpoint;

typedef struct {
    uint8_t   type;
    uint8_t   rights;
    // PROCESS: pid. REPLY: caller tid
    uint32_t  id;
    // REPLY: which call of that thread
    uint32_t  seq;
    // ENDPOINT only
    Endpoint* ep;
} Cap;

// Same layout as gonj_msg in user space.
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
