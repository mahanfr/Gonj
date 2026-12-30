#include "../../gonj.h"
#include "ip.h"
#include "arp.h"
#include "icmp.h"
#include "ether.h"
#include "net.h"
#include <stdint.h>

uint16_t ip_checksum(const void *data, size_t len) {
    const uint8_t* p = data;
    uint32_t sum = 0;
    for(; len >= 2; p += 2, len -= 2) {
        uint16_t w;
        memcpy(&w, p, 2);
        sum += w;
    }
    if (len) sum += *p;
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return (uint16_t) ~sum;
}

bool ip_handle(NetIF* nif, const uint8_t* data, uint16_t len) {
    IPHeader iph;
    if (len < sizeof(IPHeader)) return false;
    memcpy(&iph, data, sizeof(iph));
    if (iph.ipv != IPV(4)) return false;
    if (ip_checksum(data, sizeof(iph))) return false;
    if (memcmp(iph.destAddr, nif->ip, 4)) return false;
    if (gonj_ntoh16(iph.fragment) & 0x3FFF) return false;

    uint16_t total = gonj_ntoh16(iph.totalLength);
    if (total < sizeof(iph) || total > len) return false;

    const uint8_t* payload = data + sizeof(iph);
    uint16_t payloadLen = (uint16_t) (total - sizeof(iph));

    switch (iph.protocol) {
        case IP_PROTO_ICMP:
            return icmp_handle(nif, iph.srcAddr, iph.ttl, payload, payloadLen);
        default: return false;
    };
    return true;
}

static bool same_subnet(const NetIF* nif, const uint8_t ip[4]) {
    for (int i = 0; i < 4; i++)
        if ((ip[i] ^ nif->ip[i]) & nif->netmask[i]) return false;
    return true;
}

bool ip_send(NetIF* nif, const uint8_t dst[4], uint8_t protocol, const void* payload, uint16_t len) {
    static uint16_t nextIdent;
    static uint8_t  frame[sizeof(EtherHeader) + sizeof(IPHeader) + IP_MAX_PAYLOAD];
    if (len > IP_MAX_PAYLOAD) return false;

    const uint8_t* hop = same_subnet(nif, dst) ? dst : nif->gateway;
    EtherHeader eth;
    if (!arp_lookup(hop, eth.destMac)) { arp_request(nif, hop); return false; }
    memcpy(eth.srcMac, nif->mac, 6);
    eth.etherType = gonj_hton16(ETHERTYPE_IPV4);

    IPHeader iph = {
        .ipv         = IPV(4),
        .tos         = IP_TOS(IP_DSCP_STD, IP_ECN_NONE),
        .totalLength = gonj_hton16((uint16_t)(sizeof(iph) + len)),
        .ident       = gonj_hton16(nextIdent++),
        .fragment    = gonj_hton16(Fragment(IP_FLAG_DONT_FRAG, 0)),
        .ttl         = 64,
        .protocol    = protocol,
    };
    memcpy(iph.srcAddr, nif->ip, 4);
    memcpy(iph.destAddr, dst, 4);
    iph.checksum = ip_checksum(&iph, sizeof(iph));

    size_t n = sizeof(eth) + sizeof(iph) + len;
    memcpy(frame, &eth, sizeof(eth));
    memcpy(frame + sizeof(eth), &iph, sizeof(iph));
    memcpy(frame + sizeof(eth) + sizeof(iph), payload, len);
    if (n < 60) { memset(frame + n, 0, 60 - n); n = 60; }
    return nif->send(frame, (uint16_t) n);
}
