#ifndef LIB_NET_H
#define LIB_NET_H

#include <stdint.h>
#include <stdbool.h>

typedef struct {
    uint8_t  mac[6];
    uint32_t ip, gateway, netmask;
    bool   (*send)(const void* frame, uint16_t len);
} NetIF;

void net_input(NetIF* nif, const uint8_t* frame, uint16_t len);
void net_tick(NetIF* nif, uint64_t now_ms);

#endif // !LIB_NET_H
