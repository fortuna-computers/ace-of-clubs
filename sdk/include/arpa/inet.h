// Address text for programs (task 8.8): "192.168.0.1" and "::1" to and
// from struct in_addr / in6_addr.
//
// inet_pton gives 1, 0 for text that is not an address, -1 (EAFNOSUPPORT)
// for an unknown family. inet_ntop gives dst, or NULL (ENOSPC: dst too
// small; EAFNOSUPPORT). inet_addr gives INADDR_NONE for bad text.
// inet_ntoa writes to one buffer per process, overwritten by the next call
// (also from another thread).
#pragma once

#include <netinet/in.h>

#ifdef __cplusplus
extern "C" {
#endif

int inet_pton(int af, const char *src, void *dst);
const char *inet_ntop(int af, const void *src, char *dst, socklen_t size);
in_addr_t inet_addr(const char *cp);
int inet_aton(const char *cp, struct in_addr *addr);
char *inet_ntoa(struct in_addr addr);

#ifdef __cplusplus
}
#endif
