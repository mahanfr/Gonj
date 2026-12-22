#include "ipc.h"
#include <stdbool.h>
#include <stddef.h>
#include "../boot/bundle.h"
#include "../memory.h"
#include "../memory/heap.h"
#include "../paging/address_space.h"
#include "hw.h"
#include "shm.h"

// The kernel is non-preemptible on one CPU and syscalls run with IF=0, so nothing here
// needs a lock. SMP will need one.

struct Endpoint {
    // all capabilities and kernel references
    uint32_t refs;
    // the ones with R_RECV; 0 means nobody can ever receive
    uint32_t recvRefs;
    // notification bits
    uint64_t pending;
    Thread*  senders;
    Thread*  receivers;
};

static void Enqueue(Thread** q, Thread* t, struct Endpoint* ep) {
    while (*q) q = &(*q)->qnext;
    t->qnext = NULL;
    t->waitingOn = ep;
    *q = t;
}

static void Unlink(Thread** q, Thread* t) {
    for (; *q; q = &(*q)->qnext)
        if (*q == t) { *q = t->qnext; break; }
}

static Thread* Dequeue(Thread** q) {
    Thread* t = *q;
    if (t) { *q = t->qnext; t->waitingOn = NULL; }
    return t;
}

static void Finish(Thread* t, int64_t result) {
    t->ipcResult = result;
    t->replySeq = 0;
    t->wantsReply = false;
    Sched_Wake(t);
}

static void CapRef(const Cap* c) {
    if (c->type == CAP_MEM) { c->shm->refs++; return;}
    if (c->type != CAP_ENDPOINT) return;
    c->ep->refs++;
    if (c->rights & R_RECV) c->ep->recvRefs++;
}

static void CapDrop(Cap* c) {
    Cap old = *c;
    MEM_Set(c, 0, sizeof(*c));

    if (old.type == CAP_REPLY) {
        // closed without answering (or the server died): don't leave the caller hanging
        Thread* t = Sched_FindThread(old.id);
        if (t && t->replySeq == old.seq) Finish(t, E_DEAD);
        return;
    }
    if (old.type == CAP_MEM) { Shm_Release(old.shm); return; }
    if (old.type != CAP_ENDPOINT) return;

    Endpoint* ep = old.ep;
    if ((old.rights & R_RECV) && --ep->recvRefs == 0) {
        Thread* t;
        while ((t = Dequeue(&ep->senders)) != NULL) {
            CapDrop(&t->xfer);
            Finish(t, E_DEAD);
        }
    }
    if (--ep->refs == 0) MEM_Free(ep);
}

// Takes over the reference held by c, also on failure.
static uint32_t CapInstall(Process* p, Cap c) {
    if (c.type == CAP_NONE) return HANDLE_NONE;
    for (uint32_t i = 0; i < CAP_SLOTS; i++)
        if (p->caps[i].type == CAP_NONE) { p->caps[i] = c; return i; }
    CapDrop(&c);
    return HANDLE_NONE;
}

static Cap* CapGet(Process* p, uint64_t h, CapType type, uint8_t rights, int64_t* err) {
    if (h >= CAP_SLOTS || p->caps[h].type != type) { *err = E_BADH; return NULL; }
    if ((p->caps[h].rights & rights) != rights)     { *err = E_RIGHTS; return NULL; }
    return &p->caps[h];
}

static bool HasFreeSlot(const Process* p) {
    for (uint32_t i = 0; i < CAP_SLOTS; i++)
        if (p->caps[i].type == CAP_NONE) return true;
    return false;
}

// Reads the user message into t->msg and takes a reference on the passed capability.
static int64_t LoadMsg(Thread* t, uint64_t uptr) {
    Process* p = t->proc;
    if (!AS_CopyFromUser(p->as, uptr, &t->msg, sizeof(IpcMsg))) return E_INVAL;
    if (t->msg.label == MSG_NOTIFY) return E_INVAL;

    MEM_Set(&t->xfer, 0, sizeof(t->xfer));
    if (t->msg.handle != HANDLE_NONE) {
        uint32_t h = t->msg.handle;
        if (h >= CAP_SLOTS || p->caps[h].type == CAP_NONE) return E_BADH;
        if (!(p->caps[h].rights & R_DUP)) return E_RIGHTS;
        t->xfer = p->caps[h];
        CapRef(&t->xfer);
    }
    return 0;
}

// Moves from's message (and capability) into to's kernel buffer.
static void Transfer(Thread* from, Thread* to) {
    to->msg = from->msg;
    to->msg.handle = CapInstall(to->proc, from->xfer);
    to->msg.reply = HANDLE_NONE;
    MEM_Set(&from->xfer, 0, sizeof(from->xfer));
}

// Hands a queued or arriving message to a receiver. False: the sender was failed,
// the receiver should keep waiting.
static bool Deliver(Thread* s, Thread* r) {
    if (s->wantsReply && !HasFreeSlot(r->proc)) {
        CapDrop(&s->xfer);
        Finish(s, E_NOMEM);
        return false;
    }
    uint32_t reply = HANDLE_NONE;
    if (s->wantsReply) {
        if (++s->callSeq == 0) s->callSeq = 1;
        // now waiting for this reply
        s->replySeq = s->callSeq;
        s->waitingOn = NULL;
        Cap c = { .type = CAP_REPLY, .id = s->id, .seq = s->callSeq };
        reply = CapInstall(r->proc, c);
    }
    // if the table is now full, msg.handle is NONE
    Transfer(s, r);
    r->msg.reply = reply;
    if (!s->wantsReply) Finish(s, 0);
    return true;
}

static void Signal(Endpoint* ep, uint64_t bits) {
    ep->pending |= bits;
    if (!ep->pending) return;
    Thread* r = Dequeue(&ep->receivers);
    if (!r) return;
    MEM_Set(&r->msg, 0, sizeof(IpcMsg));
    r->msg.label = MSG_NOTIFY;
    r->msg.data[0] = ep->pending;
    r->msg.handle = r->msg.reply = HANDLE_NONE;
    ep->pending = 0;
    Finish(r, 0);
}

static int64_t StoreMsg(Thread* t, uint64_t uptr) {
    return AS_CopyToUser(t->proc->as, uptr, &t->msg, sizeof(IpcMsg)) ? 0 : E_INVAL;
}

static int64_t DoSend(Thread* t, uint64_t h, uint64_t uptr, bool call) {
    int64_t err;
    if (!CapGet(t->proc, h, CAP_ENDPOINT, R_SEND, &err)) return err;
    if ((err = LoadMsg(t, uptr)) != 0) return err;

    Endpoint* ep = t->proc->caps[h].ep;
    if (ep->recvRefs == 0) { CapDrop(&t->xfer); return E_DEAD; }

    t->wantsReply = call;
    t->ipcResult = 0;

    bool delivered = false;
    Thread* r = Dequeue(&ep->receivers);
    if (r) {
        delivered = Deliver(t, r);
        if (delivered) Finish(r, 0);
        else { Enqueue(&ep->receivers, r, ep); return t->ipcResult; }
    }
    // a plain send that was delivered is done; a call still waits for its reply
    if (delivered && !call) return 0;
    if (!delivered) Enqueue(&ep->senders, t, ep);
    Sched_Block();

    if (t->ipcResult == 0 && call) return StoreMsg(t, uptr);
    return t->ipcResult;
}

static int64_t DoRecv(Thread* t, uint64_t h, uint64_t uptr) {
    int64_t err;
    Cap* c = CapGet(t->proc, h, CAP_ENDPOINT, R_RECV, &err);
    if (!c) return err;
    Endpoint* ep = c->ep;

    // refuse a bad buffer before a message gets consumed
    IpcMsg probe;
    MEM_Set(&probe, 0, sizeof(probe));
    if (!AS_CopyToUser(t->proc->as, uptr, &probe, sizeof(probe))) return E_INVAL;

    if (ep->pending) {
        MEM_Set(&t->msg, 0, sizeof(IpcMsg));
        t->msg.label = MSG_NOTIFY;
        t->msg.data[0] = ep->pending;
        t->msg.handle = t->msg.reply = HANDLE_NONE;
        ep->pending = 0;
        return StoreMsg(t, uptr);
    }
    Thread* s;
    while ((s = Dequeue(&ep->senders)) != NULL)
        if (Deliver(s, t)) return StoreMsg(t, uptr);

    Enqueue(&ep->receivers, t, ep);
    Sched_Block();
    return t->ipcResult ? t->ipcResult : StoreMsg(t, uptr);
}

static int64_t DoReply(Thread* t, uint64_t h, uint64_t uptr) {
    int64_t err;
    Cap* c = CapGet(t->proc, h, CAP_REPLY, 0, &err);
    if (!c) return err;
    if ((err = LoadMsg(t, uptr)) != 0) return err;

    Thread* caller = Sched_FindThread(c->id);
    bool alive = caller && caller->replySeq == c->seq;
    MEM_Set(c, 0, sizeof(*c));

    if (!alive) { CapDrop(&t->xfer); return E_DEAD; }
    Transfer(t, caller);
    Finish(caller, 0);
    return 0;
}

static int64_t DoSpawn(Process* p, TrapFrame* tf) {
    int64_t err;
    uint64_t namePtr = tf->rsi, nameLen = tf->rdx, arg = tf->r10, list = tf->r8, count = tf->r9;
    if (!CapGet(p, tf->rdi, CAP_SPAWNER, R_SPAWN, &err)) return err;
    if (nameLen == 0 || nameLen > 31 || count > CAP_SLOTS) return E_INVAL;
    if (!HasFreeSlot(p)) return E_NOMEM;

    char name[32];
    uint32_t handles[CAP_SLOTS];
    if (!AS_CopyFromUser(p->as, namePtr, name, nameLen)) return E_INVAL;
    name[nameLen] = 0;
    if (count && !AS_CopyFromUser(p->as, list, handles, count * sizeof(uint32_t))) return E_INVAL;

    // check everything before creating anything
    for (uint64_t i = 0; i < count; i++) {
        uint32_t h = handles[i];
        if (h >= CAP_SLOTS || p->caps[h].type == CAP_NONE) return E_BADH;
        if (!(p->caps[h].rights & R_DUP)) return E_RIGHTS;
    }
    const BundleEntry* e = Bundle_Find(name);
    if (!e) return E_INVAL;
    // the child can't run before we return (IF=0), so filling its table now is safe
    Process* child = Proc_SpawnElf(e->name, e->data, e->size, arg);
    if (!child) return E_NOMEM;

    // child sees them as handles 0..count-1
    for (uint64_t i = 0; i < count; i++) {
        child->caps[i] = p->caps[handles[i]];
        CapRef(&child->caps[i]);
    }
    Cap c = { .type = CAP_PROCESS, .rights = R_KILL | R_WATCH | R_DUP, .id = child->pid };
    return CapInstall(p, c);
}

static int64_t DoWatch(Process* p, uint64_t ph, uint64_t eh, uint64_t bits) {
    int64_t err;
    Cap* pc = CapGet(p, ph, CAP_PROCESS, R_WATCH, &err);
    if (!pc) return err;
    Cap* ec = CapGet(p, eh, CAP_ENDPOINT, R_SEND, &err);
    if (!ec) return err;
    if (!bits) return E_INVAL;

    Process* target = Sched_FindProcess(pc->id);
    if (!target) { Signal(ec->ep, bits); return 0; }

    CapDrop(&target->watch);
    target->watch = *ec;
    target->watch.rights = R_SEND;
    CapRef(&target->watch);
    target->watchBits = bits;
    return 0;
}

Cap* Ipc_CapGet(Process* p, uint64_t h, CapType t, uint8_t r, int64_t* e) {
    return CapGet(p, h, t, r, e);
}

void     Ipc_CapRef(const Cap* c)   { CapRef(c); }
void     Ipc_CapDrop(Cap* c)        { CapDrop(c); }
uint32_t Ipc_CapInstall(Process* p, Cap c) { return CapInstall(p, c); }
bool     Ipc_HasFreeSlot(const Process* p) { return HasFreeSlot(p); }
void     Ipc_Signal(Endpoint* ep, uint64_t bits) { Signal(ep, bits); }

void Ipc_ThreadAbort(Thread* t) {
    if (t->waitingOn) {
        Unlink(&t->waitingOn->senders, t);
        Unlink(&t->waitingOn->receivers, t);
        t->waitingOn = NULL;
    }
    t->replySeq = 0;
    CapDrop(&t->xfer);
}

void Ipc_ProcessCleanup(Process* p) {
    for (uint32_t i = 0; i < CAP_SLOTS; i++) CapDrop(&p->caps[i]);
    if (p->watch.type == CAP_ENDPOINT) Signal(p->watch.ep, p->watchBits);
    CapDrop(&p->watch);
    Shm_ProcessCleanup(p);
    Hw_ProcessCleanup(p);
}

void Ipc_GrantSpawner(Process* p) {
    Cap c = { .type = CAP_SPAWNER, .rights = R_SPAWN | R_DUP };
    (void) CapInstall(p, c);
}

int64_t Ipc_Syscall(TrapFrame* tf) {
    Thread* t = Thread_Current();
    Process* p = Proc_Current();
    if (!t || !p) return E_INVAL;
    int64_t err;

    switch (tf->rax) {
    case SYS_SPAWN: return DoSpawn(p, tf);
    case SYS_SEND:  return DoSend(t, tf->rdi, tf->rsi, false);
    case SYS_CALL:  return DoSend(t, tf->rdi, tf->rsi, true);
    case SYS_RECV:  return DoRecv(t, tf->rdi, tf->rsi);
    case SYS_REPLY: return DoReply(t, tf->rdi, tf->rsi);
    case SYS_WATCH: return DoWatch(p, tf->rdi, tf->rsi, tf->rdx);

    case SYS_EP_CREATE: {
        if (!HasFreeSlot(p)) return E_NOMEM;
        Endpoint* ep = MEM_Malloc(sizeof(Endpoint));
        if (!ep) return E_NOMEM;
        MEM_Set(ep, 0, sizeof(*ep));
        Cap c = { .type = CAP_ENDPOINT, .rights = R_SEND | R_RECV | R_DUP, .ep = ep };
        CapRef(&c);
        return CapInstall(p, c);
    }
    case SYS_NOTIFY: {
        Cap* c = CapGet(p, tf->rdi, CAP_ENDPOINT, R_SEND, &err);
        if (!c) return err;
        Signal(c->ep, tf->rsi);
        return 0;
    }
    case SYS_CLOSE:
        if (tf->rdi >= CAP_SLOTS || p->caps[tf->rdi].type == CAP_NONE) return E_BADH;
        CapDrop(&p->caps[tf->rdi]);
        return 0;

    case SYS_DUP: {
        if (tf->rdi >= CAP_SLOTS || p->caps[tf->rdi].type == CAP_NONE) return E_BADH;
        Cap c = p->caps[tf->rdi];
        if (!(c.rights & R_DUP)) return E_RIGHTS;
        if (!HasFreeSlot(p)) return E_NOMEM;
        c.rights &= (uint8_t) tf->rsi;
        CapRef(&c);
        return CapInstall(p, c);
    }
    case SYS_KILL: {
        Cap* c = CapGet(p, tf->rdi, CAP_PROCESS, R_KILL, &err);
        if (!c) return err;
        if (c->id == p->pid) Thread_Exit();
        return Sched_KillProcess(c->id) ? 0 : E_DEAD;
    }
    default: return Hw_Syscall(tf);
    }
}
