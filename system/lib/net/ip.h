#ifndef LIB_NET_IP
#define LIB_NET_IP

#include "net.h"
#include <stddef.h>
#include <stdint.h>

#define IP_MAX_PAYLOAD     1480
// Standard
#define IP_DSCP_STD        0x00
#define IP_ECN_NONE        0b00

#define IP_FLAG_DONT_FRAG  0b010
#define IP_FLAG_MORE_FRAG  0b001

#define IP_PROTO_ICMP      0x01
#define IP_PROTO_TCP       0x06
#define IP_PROTO_UDP       0x11

#define IPV(v)         (((v) << 4)  | 0x5)
#define IP_TOS(d, e)   (((d) << 2)  | ((e) & 0x3))
#define Fragment(f, s) (((f) << 13) | ((s) & 0x1FFF))

typedef struct {
    // Version and Internet Header Lenghth
    // Only supprot IHL = 5
    uint8_t  ipv;
    // Type of service |DSCP 6bit | ECN 2 bit|
    uint8_t  tos;
    uint16_t totalLength;
    uint16_t ident;
    // Fragments | flags 3bit | fragment offset 13 bit|
    uint16_t fragment;
    uint8_t  ttl;
    uint8_t  protocol;
    uint16_t checksum;
    uint8_t  srcAddr[4];
    uint8_t  destAddr[4];
} __attribute__((packed)) IPHeader;

uint16_t ip_checksum(const void* data, size_t len);
bool ip_handle(NetIF* nif, const uint8_t* data, uint16_t len);
bool ip_send(NetIF* nif, const uint8_t dst[4], uint8_t protocol, const void* payload, uint16_t len);

#endif // !LIB_NET_IP
