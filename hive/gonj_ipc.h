#ifndef GONJ_IPC_H
#define GONJ_IPC_H

#include "gonj.h"

#define HANDLE_NONE 0xFFFFFFFFu
#define MSG_NOTIFY  (~0ULL)

#define R_SEND  (1u << 0)
#define R_RECV  (1u << 1)
#define R_DUP   (1u << 2)
#define R_KILL  (1u << 3)
#define R_WATCH (1u << 4)
#define R_SPAWN (1u << 5)

typedef struct {
    uint64_t label;
    uint64_t data[4];
    uint32_t handle;
    uint32_t reply;
} gonj_msg;

// All return >= 0 on success, negative on error.
int64_t gonj_spawn_caps(int spawner, const char* name, uint64_t arg, const uint32_t* caps, uint64_t n);
int64_t gonj_ep_create(void);
int64_t gonj_send(int ep, gonj_msg* m);
int64_t gonj_call(int ep, gonj_msg* m);
int64_t gonj_recv(int ep, gonj_msg* m);
int64_t gonj_reply(int reply, gonj_msg* m);
int64_t gonj_notify(int ep, uint64_t bits);
int64_t gonj_close(int h);
int64_t gonj_dup(int h, uint32_t rights);
int64_t gonj_kill(int proc);
int64_t gonj_watch(int proc, int ep, uint64_t bits);

#endif
