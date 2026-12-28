#ifndef LIB_NET_ARP
#define LIB_NET_ARP

#include "net.h"
#include <stdint.h>

#define APR_ETHER_TYPE      0x0806

#define ARP_ETHER_HTYPE     0x01
#define ARP_ETHER_HLEN      0x06

#define ARP_IPV4_PTYPE      0x0800
#define ARP_IPV4_PLEN       0x04

#define ARP_OPER_REQ        0x01
#define ARP_OPER_RPLY       0x02

typedef struct {
    uint16_t  htype;    // Hardware type
    uint16_t  ptype;    // Protocol type
    uint8_t   hlen;     // Hardware address length (Ethernet = 6)
    uint8_t   plen;     // Protocol address length (IPv4 = 4)
    uint16_t  opcod;    // ARP Operation Code
    uint8_t   srchw[6]; // Source hardware address - hlen bytes
    uint8_t   srcpr[4]; // Source protocol address - plen bytes
    uint8_t   dsthw[6]; // Destination hardware address - hlen bytes
    uint8_t   dstpr[4]; // Destination protocol address - plen bytes
} ARPHeader;

// broadcast to find mac of the ip owner
bool arp_request(NetIF* nif, const uint8_t destIp[4]);
// answer a request by MAC
bool arp_reply(NetIF* nif, const ARPHeader* req);
// handle a received ARP packet
void arp_input(NetIF* nif, const uint8_t* data, uint16_t len);
// true and fills mac if ip is in the cache
bool arp_lookup(const uint8_t ip[4], uint8_t mac[6]);

#endif // !LIB_NET_ARP
