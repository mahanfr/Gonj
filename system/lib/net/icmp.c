#include "../../gonj.h"
#include "icmp.h"
#include "ip.h"
#include <stdint.h>

#define PING_DATA 32

static EchoReply g_reply;
static bool g_haveReply;

bool icmp_handle(NetIF *nif, const uint8_t *src, uint8_t ttl, const uint8_t* data, uint16_t len) {
    static uint8_t msg[IP_MAX_PAYLOAD];
    ICMPHeader h;
    if (len < sizeof(h) || len > sizeof(msg) || ip_checksum(data, len)) return false;
    memcpy(&h, data, sizeof(h));
    if (h.type == ICMP_TYP_ECHO_REQ) {
        // same ident, seq and data; only type and checksum change
        h.type = ICMP_TYP_ECHO_RLY;
        h.checksum = 0;
        memcpy(msg, data, len);
        memcpy(msg, &h, sizeof(h));
        h.checksum = ip_checksum(msg, len);
        memcpy(msg, &h, sizeof(h));
        return ip_send(nif, src, IP_PROTO_ICMP, msg, len);
    } else if (h.type == ICMP_TYP_ECHO_RLY) {
        memcpy(g_reply.src, src, 4);
        g_reply.ttl   = ttl;
        g_reply.ident = gonj_ntoh16(h.ident);
        g_reply.seq   = gonj_ntoh16(h.seq);
        g_haveReply = true;
        return true;
    }
    return false;
}

bool icmp_echo_request(NetIF* nif, const uint8_t dst[4], uint16_t ident, uint16_t seq) {
    uint8_t msg[sizeof(ICMPHeader) + PING_DATA];
    ICMPHeader h = { .type = ICMP_TYP_ECHO_REQ, .ident = gonj_hton16(ident), .seq = gonj_hton16(seq) };
    for (int i = 0; i < PING_DATA; i++) msg[sizeof(h) + i] = (uint8_t)('a' + i % 26);
    memcpy(msg, &h, sizeof(h));
    h.checksum = ip_checksum(msg, sizeof(msg));
    memcpy(msg, &h, sizeof(h));
    return ip_send(nif, dst, IP_PROTO_ICMP, msg, sizeof(msg));
}

bool icmp_take_reply(EchoReply* out) {
    if (!g_haveReply) return false;
    g_haveReply = false;
    *out = g_reply;
    return true;
}
