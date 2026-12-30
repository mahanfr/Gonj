#ifndef LIB_NET_H
#define LIB_NET_H

#include <stdint.h>
#include <stdbool.h>

typedef struct {
    uint8_t mac[6];
    uint8_t ip[4];
    uint8_t gateway[4];
    uint8_t netmask[4];
    bool   (*send)(const void* frame, uint16_t len);
} NetIF;

void net_input(NetIF* nif, const uint8_t* frame, uint16_t len);
bool net_tick(NetIF* nif, uint64_t now_ms);

#endif // !LIB_NET_H
