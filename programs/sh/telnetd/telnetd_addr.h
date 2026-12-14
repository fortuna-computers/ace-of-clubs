// Which peers may connect to telnetd (task 8.6a). Host-tested.
#pragma once
#include <stdint.h>

// addr: the peer's IPv4 address in host order. allow_any: 1 for `allow = any`.
// Under `lan` only loopback (127/8), 10/8, 172.16/12, 192.168/16 and 169.254/16 pass.
int telnetd_allowed(uint32_t addr, int allow_any);
