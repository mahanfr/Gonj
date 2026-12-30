#include "../lib/drivers/net/e1000.h"
#include "../lib/proto/net.h"
#include <stdint.h>

#define H_NET  3
#define H_MSI  4
#define EV_NIC 1

static E1000 g_nic;
static uint8_t* g_buf;

int gonj_main(uint64_t barSize) {
    if (!e1000_init(&g_nic, H_CFG, H_BAR, barSize, H_DMA)) {
        gonj_log("netd: e1000 init failed");
        return 1;
    }
    gonj_log("netd: Ethernet up");

    for (;;) {
        gonj_msg m;
        if (gonj_recv(H_NET, &m) < 0) return 1;
        if (m.label == MSG_NOTIFY) continue;

        gonj_msg rep = { .handle = HANDLE_NONE };
        rep.data[0] = (uint64_t) -1;

        if (m.label == NET_OPEN && m.handle != HANDLE_NONE) {
            if (g_buf) gonj_shm_unmap(g_buf);
            g_buf = gonj_shm_map((int) m.handle);
            if (g_buf) {
                // drop frames that arrived while nobody was listening
                while (e1000_receive(&g_nic, g_buf + NET_RX_OFF, NET_FRAME_MAX) > 0) {}
                rep.data[0] = 0;
                rep.data[1] = g_nic.macAddr;
            }
        } else if (m.label == NET_SEND && g_buf && m.data[0] <= NET_FRAME_MAX) {
            if (e1000_send(&g_nic, g_buf + NET_TX_OFF, (uint16_t) m.data[0])) rep.data[0] = 0;
        } else if (m.label == NET_RECV && g_buf) {
            rep.data[0] = 0;
            rep.data[1] = (uint64_t) e1000_receive(&g_nic, g_buf + NET_RX_OFF, NET_FRAME_MAX);
        }

        if (m.handle != HANDLE_NONE) gonj_close((int) m.handle);
        if (m.reply != HANDLE_NONE) gonj_reply((int) m.reply, &rep);
    }
}
