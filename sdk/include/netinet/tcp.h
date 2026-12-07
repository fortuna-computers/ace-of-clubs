// TCP socket options for programs (task 8.8): setsockopt(s, IPPROTO_TCP,
// ...). lwIP's numbers.
#pragma once

#define TCP_NODELAY     0x01   // int: send at once, don't gather small writes
#define TCP_KEEPALIVE   0x02   // int: idle ms before keep-alive probes
#define TCP_KEEPIDLE    0x03   // int: idle seconds before keep-alive probes
#define TCP_KEEPINTVL   0x04   // int: seconds between probes
#define TCP_KEEPCNT     0x05   // int: probes before giving up
