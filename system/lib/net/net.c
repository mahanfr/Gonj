#include "net.h"
#include "arp.h"
#include "ether.h"
#include "../../gonj.h"
#include <stdint.h>

void net_input(NetIF* nif, const uint8_t* frame, uint16_t len) {
    if (len < sizeof(EtherHeader)) return;
    EtherHeader eth;
    memcpy(&eth, frame, sizeof(eth));
    const uint8_t* payload = frame + sizeof(eth);
    uint64_t payloadLen = (uint16_t) (len - sizeof(eth));
    switch (gonj_ntoh16(eth.etherType)) {
        case ETHERTYPE_ARP: arp_input(nif, payload, payloadLen); break;
        case ETHERTYPE_IPV4: break;
    }
}

void net_tick(NetIF* nif, uint64_t now_ms) {
    static uint64_t nextTry;
    static bool resolved;
    static int tries;

    if (resolved) return;
    if (tries > 5) {
        gonj_log("net/arp: request timeout after 5s");
        return;
    }

    uint8_t mac[6];
    if (arp_lookup(nif->gateway, mac)) {
        resolved = true;
        gonj_logf("net/arp: gateway is at %02x:%02x:%02x:%02x:%02x:%02x",
                  mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        return;
    }
    if (now_ms < nextTry) return;
    nextTry = now_ms + 1000;
    tries ++;
    if (!arp_request(nif, nif->gateway)) gonj_log("net/arp: request not sent");
}
