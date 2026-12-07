// Internet addresses for programs (task 8.8): IPv4 and IPv6 socket
// addresses, protocols and byte-order helpers. lwIP's layout and numbers,
// like <sys/socket.h>. Addresses and ports are in network byte order
// (htons(80), htonl(INADDR_LOOPBACK)).
#pragma once

#include <stdint.h>
#include <sys/socket.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint16_t in_port_t;
typedef uint32_t in_addr_t;

struct in_addr {
    in_addr_t s_addr;
};

struct in6_addr {
    union {
        uint32_t u32_addr[4];
        uint8_t  u8_addr[16];
    } un;
};
#define s6_addr un.u8_addr

struct sockaddr_in {
    uint8_t        sin_len;
    sa_family_t    sin_family;   // AF_INET
    in_port_t      sin_port;
    struct in_addr sin_addr;
    char           sin_zero[8];
};

struct sockaddr_in6 {
    uint8_t         sin6_len;
    sa_family_t     sin6_family;    // AF_INET6
    in_port_t       sin6_port;
    uint32_t        sin6_flowinfo;
    struct in6_addr sin6_addr;
    uint32_t        sin6_scope_id;
};

// In host byte order, as on Unix: htonl(INADDR_LOOPBACK).
#define INADDR_ANY          ((in_addr_t)0x00000000UL)
#define INADDR_LOOPBACK     ((in_addr_t)0x7f000001UL)
#define INADDR_BROADCAST    ((in_addr_t)0xffffffffUL)
#define INADDR_NONE         ((in_addr_t)0xffffffffUL)

#define IN6ADDR_ANY_INIT      {{{0, 0, 0, 0}}}
#define IN6ADDR_LOOPBACK_INIT {{{0, 0, 0, 0x01000000UL}}}   // ::1, bytes in network order
// Macros, not the variables of Unix: programs get no data symbols.
#define in6addr_any       ((const struct in6_addr)IN6ADDR_ANY_INIT)
#define in6addr_loopback  ((const struct in6_addr)IN6ADDR_LOOPBACK_INIT)

#define INET_ADDRSTRLEN     16
#define INET6_ADDRSTRLEN    46

#define IPPROTO_IP      0
#define IPPROTO_ICMP    1
#define IPPROTO_TCP     6
#define IPPROTO_UDP     17
#define IPPROTO_IPV6    41
#define IPPROTO_ICMPV6  58
#define IPPROTO_RAW     255

// IPPROTO_IP options
#define IP_TOS              1
#define IP_TTL              2
#define IP_ADD_MEMBERSHIP   3
#define IP_DROP_MEMBERSHIP  4
#define IP_MULTICAST_TTL    5
#define IP_MULTICAST_IF     6
#define IP_MULTICAST_LOOP   7
#define IP_PKTINFO          8

struct ip_mreq {
    struct in_addr imr_multiaddr;   // the group
    struct in_addr imr_interface;   // local address, or INADDR_ANY
};

// IPPROTO_IPV6 options
#define IPV6_V6ONLY         27

#define IN6_IS_ADDR_UNSPECIFIED(a) \
    ((a)->un.u32_addr[0] == 0 && (a)->un.u32_addr[1] == 0 \
     && (a)->un.u32_addr[2] == 0 && (a)->un.u32_addr[3] == 0)
#define IN6_IS_ADDR_LOOPBACK(a) \
    ((a)->un.u32_addr[0] == 0 && (a)->un.u32_addr[1] == 0 \
     && (a)->un.u32_addr[2] == 0 && (a)->un.u32_addr[3] == 0x01000000UL)

// The CPU is little-endian; the network is big-endian.
static inline uint16_t htons(uint16_t x) { return __builtin_bswap16(x); }
static inline uint16_t ntohs(uint16_t x) { return __builtin_bswap16(x); }
static inline uint32_t htonl(uint32_t x) { return __builtin_bswap32(x); }
static inline uint32_t ntohl(uint32_t x) { return __builtin_bswap32(x); }

#ifdef __cplusplus
}
#endif
