#include "client.h"
#include "../../gonj_ipc.h"
#include "../proto/net.h"

static int g_netd;
static uint8_t* g_buf;

static bool call(gonj_msg* m) {
    return gonj_call(g_netd, m) >= 0 && (int64_t) m->data[0] == 0;
}

static bool send_frame(const void* frame, uint16_t len) {
    if (len > NET_FRAME_MAX) return false;
    memcpy(g_buf + NET_TX_OFF, frame, len);
    gonj_msg m = { .label = NET_SEND, .data = { len }, .handle = HANDLE_NONE };
    return call(&m);
}

bool net_open(int netd, NetIF* nif) {
    g_netd = netd;
    int shm = (int) gonj_shm_create(4096);
    if (shm < 0) return false;
    g_buf = gonj_shm_map(shm);
    if (!g_buf) return false;

    gonj_msg m = { .label = NET_OPEN, .handle = (uint32_t) shm };
    if (!call(&m)) return false;
    memcpy(nif->mac, &m.data[1], 6);

    // QEMU user network defaults
    memcpy(nif->ip,      (uint8_t[4]){ 10, 0, 2, 15 }, 4);
    memcpy(nif->gateway, (uint8_t[4]){ 10, 0, 2, 2 }, 4);
    memcpy(nif->netmask, (uint8_t[4]){ 255, 255, 255, 0 }, 4);
    nif->send = send_frame;
    return true;
}

void net_poll(NetIF* nif) {
    static uint8_t frame[NET_FRAME_MAX];
    for (;;) {
        gonj_msg m = { .label = NET_RECV, .handle = HANDLE_NONE };
        if (!call(&m) || m.data[1] == 0 || m.data[1] > NET_FRAME_MAX) return;
        // copy first: a reply sent from net_input talks to netd again
        uint16_t len = (uint16_t) m.data[1];
        memcpy(frame, g_buf + NET_RX_OFF, len);
        net_input(nif, frame, len);
    }
}
