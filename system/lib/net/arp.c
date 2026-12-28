#include "arp.h"
#include "ether.h"
#include "net.h"
#include "../../gonj.h"
#include <stdint.h>

// sends a mac address broadcast to find the mac of desired ip
bool arp_request(NetIF* nif, uint8_t destIp[4]) {
    EtherHeader ethd = {0};
    memset(ethd.destMac, 0xFF, 6);
    memcpy(ethd.srcMac, nif->mac, 6);
    ethd.etherType = gonj_hton16(0x0806);
    ARPHeader arp = {0};
    arp.htype = gonj_hton16(ARP_ETHER_HTYPE);
    arp.ptype = gonj_hton16(ARP_IPV4_PTYPE);
    arp.hlen  = ARP_ETHER_HLEN;
    arp.plen  = ARP_IPV4_PLEN;
    arp.opcod = gonj_hton16(ARP_OPER_REQ);
    memcpy(arp.srchw, nif->mac, 6);
    uint32_t ip = gonj_hton16(nif->ip);
    memcpy(arp.srcpr, &ip, 4);
    memset(arp.dsthw, 0, 6);
    memcpy(arp.dstpr, destIp, 4);

    _Static_assert(sizeof(EtherHeader) == 14, "EtherHeader must be 14 bytes");
    _Static_assert(sizeof(ARPHeader)   == 28, "ARPHeader must be 28 bytes");

    uint8_t frame[60] = {0};
    memcpy(frame,                       &ethd, sizeof(EtherHeader));
    memcpy(frame + sizeof(EtherHeader), &arp,  sizeof(ARPHeader));

    return nif->send(frame, sizeof(frame));
}
