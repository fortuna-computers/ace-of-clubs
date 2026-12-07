// Ace of Clubs settings for LuaSocket, forced into every LuaSocket source
// file (kernel/main/rom.cmake) so the upstream files in programs/luasocket/
// stay unchanged. It fills in what the SDK's socket headers don't have.
#pragma once

#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>

// --- name lookup (ace_luasocket.c)
// The SDK has no h_errno and no gethostbyaddr (lwIP has no reverse DNS).
// LuaSocket's usocket.c reads h_errno after a failed lookup, so a port-owned
// variable stands in, and gethostbyname is wrapped to set it.
#define HOST_NOT_FOUND 1
extern int ace_h_errno;
#define h_errno ace_h_errno
struct hostent *ace_gethostbyname(const char *name);
#define gethostbyname ace_gethostbyname
struct hostent *gethostbyaddr(const void *addr, socklen_t len, int type);
const char *hstrerror(int err);

// --- the result of a non-blocking connect
// usocket.c asks for it with recv(fd, buf, 0, 0), which on Linux fails with the
// connect's error. lwIP's recv reports a refused connection as "closed" (0),
// so a zero-length recv asks SO_ERROR instead.
ssize_t ace_recv(int fd, void *buf, size_t len, int flags);
#define recv ace_recv

// --- IPv6 socket options
// lwIP has none of these but the group join/leave ones (its numbers); the
// others make setsockopt fail with ENOPROTOOPT, which LuaSocket reports as
// an error to the Lua program. Numbers are Linux's.
#ifndef IPV6_UNICAST_HOPS
#define IPV6_UNICAST_HOPS   16
#define IPV6_MULTICAST_IF   17
#define IPV6_MULTICAST_HOPS 18
#define IPV6_MULTICAST_LOOP 19
#endif
#ifndef IPV6_JOIN_GROUP
#define IPV6_JOIN_GROUP      12
#define IPV6_ADD_MEMBERSHIP  IPV6_JOIN_GROUP
#define IPV6_LEAVE_GROUP     13
#define IPV6_DROP_MEMBERSHIP IPV6_LEAVE_GROUP
#endif
struct ipv6_mreq {
    struct in6_addr ipv6mr_multiaddr;
    unsigned        ipv6mr_interface;
};
