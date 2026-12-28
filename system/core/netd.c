#include "../lib/drivers/net/e1000.h"
#include "../lib/net/net.h"

static E1000 g_nic;
static NetIF g_if;

static bool nic_send(const void* frame, uint16_t len) {
    return e1000_send(&g_nic, frame, len);
}

int gonj_main(uint64_t barSize) {
    if (!e1000_init(&g_nic, H_CFG, H_BAR, barSize, H_DMA)) return 1;
    memcpy(g_if.mac, &g_nic.macAddr, 6);
    g_if.send = nic_send;
    // set ip, gateway and netmask here

    static uint8_t frame[2048];
    for (;;) {
        int n;
        while ((n = e1000_receive(&g_nic, frame, sizeof(frame))) > 0)
            net_input(&g_if, frame, (uint16_t) n);
        net_tick(&g_if, gonj_uptime());
        gonj_sleep(1);
    }
}
