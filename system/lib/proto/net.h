#ifndef NETPROTO_H
#define NETPROTO_H

// Raw Ethernet protocol spoken by netd (gonj_call on the net endpoint).
// Reply: data[0] = 0 or negative on error.
//   NET_OPEN  handle = shared memory, 4096 bytes -> data[1] = MAC address
//   NET_SEND  data[0] = frame length, frame at NET_TX_OFF
//   NET_RECV  never blocks -> data[1] = frame length (0 = nothing), frame at NET_RX_OFF
// One client at a time: the last NET_OPEN wins.
#define NET_OPEN 1
#define NET_SEND 2
#define NET_RECV 3

#define NET_FRAME_MAX 2048
#define NET_TX_OFF    0
#define NET_RX_OFF    NET_FRAME_MAX

#endif
