#ifndef LIB_NET_ETHER
#define LIB_NET_ETHER

#include <stdint.h>

#define ETHERTYPE_IPV4 0x0800
#define ETHERTYPE_ARP  0x0806

typedef struct {
    // Unicast, multicast, or broadcast (FF:FF:FF:FF:FF:FF)
    uint8_t destMac[6];
    // Transmitting NIC's 48-bit MAC address
    uint8_t srcMac[6];
    // Big endian
    uint16_t etherType;
} EtherHeader;

#endif
