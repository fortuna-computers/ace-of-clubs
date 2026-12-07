// The socket ABI programs see (task 8.8): every number, struct size and
// field offset the SDK's socket headers (sdk/include/sys/socket.h,
// netinet/in.h, netinet/tcp.h, netdb.h) state. Programs' structs and flags
// pass to lwIP unchanged, so the SDK and lwIP must agree; one translation
// unit can't include both (they define the same names), so each side checks
// itself against this table: net/net_sock.c lwIP's headers, proc/proc_sock.c
// the SDK's (NET_ABI_CHECK). A mismatch stops the build.
//
// The EAI_* codes past EAI_FAMILY, NI_* and SOCK_NONBLOCK/SOCK_CLOEXEC are
// ours (lwIP has none), so only the SDK side checks them.
#pragma once

#include <stddef.h>

// X(name, value): constants both sides define.
#define NET_ABI_CONSTANTS(X) \
    X(AF_UNSPEC, 0) X(AF_INET, 2) X(AF_INET6, 10) \
    X(PF_UNSPEC, 0) X(PF_INET, 2) X(PF_INET6, 10) \
    X(SOCK_STREAM, 1) X(SOCK_DGRAM, 2) X(SOCK_RAW, 3) \
    X(SOL_SOCKET, 0xfff) \
    X(SO_DEBUG, 0x0001) X(SO_ACCEPTCONN, 0x0002) X(SO_REUSEADDR, 0x0004) \
    X(SO_KEEPALIVE, 0x0008) X(SO_DONTROUTE, 0x0010) X(SO_BROADCAST, 0x0020) \
    X(SO_LINGER, 0x0080) X(SO_OOBINLINE, 0x0100) X(SO_REUSEPORT, 0x0200) \
    X(SO_SNDBUF, 0x1001) X(SO_RCVBUF, 0x1002) X(SO_SNDTIMEO, 0x1005) \
    X(SO_RCVTIMEO, 0x1006) X(SO_ERROR, 0x1007) X(SO_TYPE, 0x1008) \
    X(SO_BINDTODEVICE, 0x100b) \
    X(MSG_PEEK, 0x01) X(MSG_WAITALL, 0x02) X(MSG_OOB, 0x04) X(MSG_TRUNC, 0x04) \
    X(MSG_CTRUNC, 0x08) X(MSG_DONTWAIT, 0x08) X(MSG_MORE, 0x10) X(MSG_NOSIGNAL, 0x20) \
    X(SHUT_RD, 0) X(SHUT_WR, 1) X(SHUT_RDWR, 2) \
    X(IPPROTO_IP, 0) X(IPPROTO_ICMP, 1) X(IPPROTO_TCP, 6) X(IPPROTO_UDP, 17) \
    X(IPPROTO_IPV6, 41) X(IPPROTO_ICMPV6, 58) X(IPPROTO_RAW, 255) \
    X(IP_TOS, 1) X(IP_TTL, 2) X(IP_ADD_MEMBERSHIP, 3) X(IP_DROP_MEMBERSHIP, 4) \
    X(IP_MULTICAST_TTL, 5) X(IP_MULTICAST_IF, 6) X(IP_MULTICAST_LOOP, 7) X(IP_PKTINFO, 8) \
    X(IPV6_V6ONLY, 27) \
    X(TCP_NODELAY, 1) X(TCP_KEEPALIVE, 2) X(TCP_KEEPIDLE, 3) X(TCP_KEEPINTVL, 4) \
    X(TCP_KEEPCNT, 5) \
    X(INADDR_ANY, 0x00000000UL) X(INADDR_LOOPBACK, 0x7f000001UL) \
    X(INADDR_BROADCAST, 0xffffffffUL) X(INADDR_NONE, 0xffffffffUL) \
    X(INET_ADDRSTRLEN, 16) X(INET6_ADDRSTRLEN, 46) \
    X(AI_PASSIVE, 0x01) X(AI_CANONNAME, 0x02) X(AI_NUMERICHOST, 0x04) \
    X(AI_NUMERICSERV, 0x08) X(AI_V4MAPPED, 0x10) X(AI_ALL, 0x20) X(AI_ADDRCONFIG, 0x40) \
    X(EAI_NONAME, 200) X(EAI_SERVICE, 201) X(EAI_FAIL, 202) X(EAI_MEMORY, 203) \
    X(EAI_FAMILY, 204) \
    X(FIONREAD, 0x4004667fUL) X(FIONBIO, 0x8004667eUL)

// Constants only the SDK defines (the kernel's own: SOCK_NONBLOCK is
// newlib's O_NONBLOCK, as on Linux).
#define NET_ABI_SDK_CONSTANTS(X) \
    X(SOCK_NONBLOCK, 0x4000) X(SOCK_CLOEXEC, 0x40000) \
    X(EAI_AGAIN, 2) X(EAI_BADFLAGS, 3) X(EAI_SOCKTYPE, 10) X(EAI_OVERFLOW, 208) \
    X(EAI_SYSTEM, 209) \
    X(NI_MAXHOST, 1025) X(NI_MAXSERV, 32) X(NI_NUMERICHOST, 0x01) \
    X(NI_NUMERICSERV, 0x02) X(NI_NOFQDN, 0x04) X(NI_NAMEREQD, 0x08) X(NI_DGRAM, 0x10)

// X(type, size)
#define NET_ABI_SIZES(X) \
    X(socklen_t, 4) X(sa_family_t, 1) X(in_port_t, 2) X(in_addr_t, 4) \
    X(struct sockaddr, 16) X(struct sockaddr_in, 16) X(struct sockaddr_in6, 28) \
    X(struct sockaddr_storage, 28) X(struct in_addr, 4) X(struct in6_addr, 16) \
    X(struct iovec, 8) X(struct msghdr, 28) X(struct cmsghdr, 12) X(struct linger, 8) \
    X(struct ip_mreq, 8) X(struct addrinfo, 32) X(struct hostent, 20)

// X(type, field, offset); the BSD length byte is at 0 in every sockaddr.
#define NET_ABI_OFFSETS(X) \
    X(struct sockaddr, sa_family, 1) X(struct sockaddr, sa_data, 2) \
    X(struct sockaddr_storage, ss_family, 1) \
    X(struct sockaddr_in, sin_family, 1) X(struct sockaddr_in, sin_port, 2) \
    X(struct sockaddr_in, sin_addr, 4) X(struct sockaddr_in, sin_zero, 8) \
    X(struct sockaddr_in6, sin6_family, 1) X(struct sockaddr_in6, sin6_port, 2) \
    X(struct sockaddr_in6, sin6_flowinfo, 4) X(struct sockaddr_in6, sin6_addr, 8) \
    X(struct sockaddr_in6, sin6_scope_id, 24) \
    X(struct in6_addr, s6_addr, 0) \
    X(struct iovec, iov_base, 0) X(struct iovec, iov_len, 4) \
    X(struct msghdr, msg_name, 0) X(struct msghdr, msg_namelen, 4) \
    X(struct msghdr, msg_iov, 8) X(struct msghdr, msg_iovlen, 12) \
    X(struct msghdr, msg_control, 16) X(struct msghdr, msg_controllen, 20) \
    X(struct msghdr, msg_flags, 24) \
    X(struct cmsghdr, cmsg_len, 0) X(struct cmsghdr, cmsg_level, 4) \
    X(struct cmsghdr, cmsg_type, 8) \
    X(struct linger, l_onoff, 0) X(struct linger, l_linger, 4) \
    X(struct ip_mreq, imr_multiaddr, 0) X(struct ip_mreq, imr_interface, 4) \
    X(struct addrinfo, ai_flags, 0) X(struct addrinfo, ai_family, 4) \
    X(struct addrinfo, ai_socktype, 8) X(struct addrinfo, ai_protocol, 12) \
    X(struct addrinfo, ai_addrlen, 16) X(struct addrinfo, ai_addr, 20) \
    X(struct addrinfo, ai_canonname, 24) X(struct addrinfo, ai_next, 28) \
    X(struct hostent, h_name, 0) X(struct hostent, h_aliases, 4) \
    X(struct hostent, h_addrtype, 8) X(struct hostent, h_length, 12) \
    X(struct hostent, h_addr_list, 16)

#define NET_ABI_CHECK_CONSTANT(name, value) \
    _Static_assert((unsigned long)(name) == (unsigned long)(value), "socket ABI: " #name);
#define NET_ABI_CHECK_SIZE(type, size) \
    _Static_assert(sizeof(type) == (size), "socket ABI: sizeof " #type);
#define NET_ABI_CHECK_OFFSET(type, field, offset) \
    _Static_assert(offsetof(type, field) == (offset), "socket ABI: " #type "." #field);

// Check every entry against the headers in scope.
#define NET_ABI_CHECK() \
    NET_ABI_CONSTANTS(NET_ABI_CHECK_CONSTANT) \
    NET_ABI_SIZES(NET_ABI_CHECK_SIZE) \
    NET_ABI_OFFSETS(NET_ABI_CHECK_OFFSET)
