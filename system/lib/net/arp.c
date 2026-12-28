#include "arp.h"
#include "ether.h"
#include "net.h"
#include "../../gonj.h"
#include <stdint.h>

_Static_assert(sizeof(EtherHeader) == 14, "EtherHeader must be 14 bytes");
_Static_assert(sizeof(ARPHeader)   == 28, "ARPHeader must be 28 bytes");

#define ARP_CACHE_SIZE 32

typedef struct {
    bool used;
    uint8_t ip[4];
    uint8_t mac[6];
} ArpEntry;

static ArpEntry g_cache[ARP_CACHE_SIZE];
static unsigned g_victim;

bool arp_lookup(const uint8_t ip[4], uint8_t mac[6]) {
    for (int i = 0; i < ARP_CACHE_SIZE; i++) {
        if (g_cache[i].used && !memcmp(g_cache[i].ip, ip, 4)) {
            memcpy(mac, g_cache[i].mac, 6);
            return true;
        }
    }
    return false;
}

// update an existing entry; add a new one only if `insert`
static void cache_put(const uint8_t ip[4], const uint8_t mac[6], bool insert) {
    ArpEntry* slot = NULL;
    for (int i = 0; i < ARP_CACHE_SIZE; i++) {
        if (g_cache[i].used && !memcmp(g_cache[i].ip, ip, 4)) {
            memcpy(g_cache[i].mac, mac, 6);
            return;
        }
        if (!g_cache[i].used && !slot) slot = &g_cache[i];
    }
    if (!insert) return;
    if (!slot) slot = &g_cache[g_victim++ % ARP_CACHE_SIZE];
    slot->used = true;
    memcpy(slot->ip, ip, 4);
    memcpy(slot->mac, mac, 6);
}

static bool arp_send(NetIF* nif, uint16_t oper, const uint8_t ethDst[6],
            const uint8_t targetHw[6], const uint8_t targetIp[4]) {
    EtherHeader eth;
    memcpy(eth.destMac, ethDst, 6);
    memcpy(eth.srcMac, nif->mac, 6);
    eth.etherType = gonj_hton16(ETHERTYPE_ARP);

    ARPHeader arp;
    arp.htype = gonj_hton16(ARP_ETHER_HTYPE);
    arp.ptype = gonj_hton16(ARP_IPV4_PTYPE);
    arp.hlen  = ARP_ETHER_HLEN;
    arp.plen  = ARP_IPV4_PLEN;
    arp.opcod = gonj_hton16(oper);
    memcpy(arp.srchw, nif->mac, 6);
    memcpy(arp.srcpr, nif->ip, 4);
    memcpy(arp.dsthw, targetHw, 6);
    memcpy(arp.dstpr, targetIp, 4);

    uint8_t frame[60] = {0};
    memcpy(frame, &eth, sizeof(eth));
    memcpy(frame + sizeof(eth), &arp,  sizeof(arp));

    return nif->send(frame, sizeof(frame));
}

bool arp_request(NetIF* nif, const uint8_t destIp[4]) {
    static const uint8_t broadcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    static const uint8_t unknown[6] = {0};
    return arp_send(nif, ARP_OPER_REQ, broadcast, unknown, destIp);
}

bool arp_reply(NetIF *nif, const ARPHeader *req) {
    return arp_send(nif, ARP_OPER_RPLY, req->srchw, req->srchw, req->srcpr);
}

void arp_input(NetIF *nif, const uint8_t *data, uint16_t len) {
    ARPHeader arp;
    if (len < sizeof(arp)) return;
    memcpy(&arp, data, sizeof(arp));

    if (arp.htype != gonj_hton16(ARP_ETHER_HTYPE) || arp.ptype != gonj_hton16(ARP_IPV4_PTYPE) ||
        arp.hlen != ARP_ETHER_HLEN || arp.plen != ARP_IPV4_PLEN) return;

    bool forUs = !memcmp(arp.dstpr, nif->ip, 4);
    static const uint8_t zero[4] = { 0 };
    if (memcmp(arp.srcpr, zero, 4)) cache_put(arp.srcpr, arp.srchw, forUs);

    if (forUs && arp.opcod == gonj_hton16(ARP_OPER_REQ)) {
        bool ok = arp_reply(nif, &arp);
        gonj_logf("arp: request from %u.%u.%u.%u, reply %s",
                  arp.srcpr[0], arp.srcpr[1], arp.srcpr[2], arp.srcpr[3], ok ? "sent" : "FAILED");
    }
}
