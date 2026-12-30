#ifndef LIB_NET_CLIENT
#define LIB_NET_CLIENT

#include "net.h"

// Connects the stack to netd and fills in nif (MAC, addresses, send).
bool net_open(int netd, NetIF* nif);
// Feeds all waiting frames to the stack.
void net_poll(NetIF* nif);

#endif
