// Pure helpers of the remote servers (task 8.6b1); see remote.h. Host-tested.
#include "remote.h"

#include <stdlib.h>

static int in_net(uint32_t addr, uint32_t net, int bits)
{
    uint32_t mask = ~0u << (32 - bits);
    return (addr & mask) == net;
}

int remote_allowed(uint32_t addr, int allow_any)
{
    if (allow_any)
        return 1;
    return in_net(addr, 0x7F000000u, 8) || in_net(addr, 0x0A000000u, 8) || in_net(addr, 0xAC100000u, 12) ||
           in_net(addr, 0xC0A80000u, 16) || in_net(addr, 0xA9FE0000u, 16);
}

int remote_secure_equal(const char *a, size_t alen, const char *b, size_t blen)
{
    size_t max = alen > blen ? alen : blen;
    unsigned diff = (unsigned)(alen ^ blen);
    for (size_t i = 0; i < max; i++) {
        unsigned ca = i < alen ? (unsigned char)a[i] : 0;
        unsigned cb = i < blen ? (unsigned char)b[i] : 0;
        diff |= ca ^ cb;
    }
    return diff == 0;
}

int remote_parse_port(const char *s, int *port)
{
    char *end;
    long v = strtol(s, &end, 10);
    if (*s < '0' || *s > '9' || *end != '\0' || v < 1 || v > 65535)
        return -1;
    *port = (int)v;
    return 0;
}
