// LAN filter of telnetd (task 8.6a); see telnetd_addr.h.
#include "telnetd_addr.h"

static int in_net(uint32_t addr, uint32_t net, int bits)
{
    uint32_t mask = ~0u << (32 - bits);
    return (addr & mask) == net;
}

int telnetd_allowed(uint32_t addr, int allow_any)
{
    if (allow_any)
        return 1;
    return in_net(addr, 0x7F000000u, 8) || in_net(addr, 0x0A000000u, 8) || in_net(addr, 0xAC100000u, 12) ||
           in_net(addr, 0xC0A80000u, 16) || in_net(addr, 0xA9FE0000u, 16);
}
