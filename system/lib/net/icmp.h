#ifndef LIB_NET_ICMP
#define LIB_NET_ICMP

#include "net.h"
#include <stdint.h>

#define ICMP_TYP_ECHO_RLY 0x00
#define ICMP_TYP_ECHO_REQ 0x08

typedef struct {
    uint8_t type;
    uint8_t code;
    uint16_t checksum;
    uint16_t ident;
    uint16_t seq;
} __attribute__((packed)) ICMPHeader;

typedef struct {
    uint8_t src[4];
    uint8_t ttl;
    uint16_t ident, seq;
} EchoReply;

bool icmp_handle(NetIF* nif, const uint8_t src[4], uint8_t ttl, const uint8_t* payload, uint16_t len);
bool icmp_echo_request(NetIF* nif, const uint8_t dest[4], uint16_t ident, uint16_t seq);
bool icmp_take_reply(EchoReply* out);

#endif // !LIB_NET_ICMP
