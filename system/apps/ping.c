#include <stdio.h>
#include "../gonj_ipc.h"
#include "../lib/net/client.h"
#include "../lib/net/icmp.h"
#include "../lib/proto/process.h"

extern const ProcessParams* __params;

// Decimal number no larger than max; advances *s past it.
static int number(const char** s, uint32_t max, uint32_t* out) {
    const char* p = *s;
    uint32_t v = 0;
    while (*p >= '0' && *p <= '9') {
        v = v * 10 + (uint32_t)(*p++ - '0');
        if (v > max) return 0;
    }
    if (p == *s) return 0;
    *s = p;
    *out = v;
    return 1;
}

static int parse_ip(const char* s, uint8_t ip[4]) {
    for (int i = 0; i < 4; i++) {
        uint32_t v;
        if (!number(&s, 255, &v)) return 0;
        ip[i] = (uint8_t) v;
        if (i < 3 && *s++ != '.') return 0;
    }
    return *s == 0;
}

int main(int argc, char** argv) {
    uint8_t ip[4];
    uint32_t count = 4;
    const char* n = argc > 2 ? argv[2] : "4";
    if (argc < 2 || !parse_ip(argv[1], ip) || !number(&n, 100000, &count) || *n || !count) {
        printf("usage: ping <a.b.c.d> [count]\n");
        return 1;
    }

    NetIF nif;
    if (__params->net == HANDLE_NONE || !net_open((int) __params->net, &nif)) {
        printf("ping: network unavailable\n");
        return 1;
    }

    uint16_t ident = (uint16_t) gonj_pid();
    uint32_t got = 0;
    printf("PING %s: 32 data bytes\n", argv[1]);

    for (uint32_t seq = 1; seq <= count; seq++) {
        if (seq > 1) gonj_sleep(1000);

        uint64_t start = gonj_uptime(), nextTry = start, sentAt = 0;
        bool sent = false, replied = false;
        for (uint64_t now = start; !replied && now - start < 1000; now = gonj_uptime()) {
            // the first try only sends an ARP request
            if (!sent && now >= nextTry) {
                sentAt = now;
                sent = icmp_echo_request(&nif, ip, ident, (uint16_t) seq);
                nextTry = now + 100;
            }
            net_poll(&nif);

            EchoReply r;
            if (sent && icmp_take_reply(&r) && r.ident == ident && r.seq == (uint16_t) seq &&
                !memcmp(r.src, ip, 4)) {
                replied = true;
                got++;
                printf("reply from %s: seq=%u ttl=%u time=%llu ms\n", argv[1], (unsigned) seq,
                       (unsigned) r.ttl, (unsigned long long)(gonj_uptime() - sentAt));
            } else {
                gonj_sleep(1);
            }
        }
        if (!replied) printf("seq=%u: %s\n", (unsigned) seq, sent ? "timed out" : "host unreachable");
    }

    printf("%u sent, %u received\n", (unsigned) count, (unsigned) got);
    return got ? 0 : 1;
}
