// Name lookup for programs (task 8.8): host names to addresses through
// lwIP's DNS client (the DNS server comes from DHCP, so a name needs Wi-Fi
// up; "localhost" and numeric addresses always work).
//
// getaddrinfo: services are port numbers only ("80", not "http"; else
// EAI_SERVICE). A name answers one family: IPv4 when it has one (hints'
// AF_UNSPEC), else IPv6. The list is the program's memory: freeaddrinfo
// frees it, and so does the program's end. ai_addrlen is the address's own
// size. A lookup waits inside lwIP (a few seconds at most); Ctrl-C or kill
// lands when it returns.
//
// getnameinfo: numeric only: the address as text, the port as a number,
// whatever the flags (NI_NAMEREQD gives EAI_NONAME: no reverse DNS).
//
// gethostbyname: one buffer per process, overwritten by the next call;
// NULL when the name is not found. No gethostbyaddr, no h_errno.
//
// Error codes are lwIP's (not negative as on Linux); gai_strerror names
// them.
#pragma once

#include <netinet/in.h>
#include <sys/socket.h>

#ifdef __cplusplus
extern "C" {
#endif

struct addrinfo {
    int              ai_flags;
    int              ai_family;
    int              ai_socktype;
    int              ai_protocol;
    socklen_t        ai_addrlen;
    struct sockaddr *ai_addr;
    char            *ai_canonname;
    struct addrinfo *ai_next;
};

struct hostent {
    char  *h_name;
    char **h_aliases;     // none: an empty list
    int    h_addrtype;    // AF_INET or AF_INET6
    int    h_length;      // bytes in each address
    char **h_addr_list;   // NULL-terminated
};
#define h_addr h_addr_list[0]

// ai_flags
#define AI_PASSIVE      0x01   // no host: the any address, for bind()
#define AI_CANONNAME    0x02   // ai_canonname: the name as asked
#define AI_NUMERICHOST  0x04   // the host must be an address, no lookup
#define AI_NUMERICSERV  0x08   // accepted: services are always numbers
#define AI_V4MAPPED     0x10
#define AI_ALL          0x20   // accepted, ignored
#define AI_ADDRCONFIG   0x40   // accepted, ignored

// getaddrinfo and getnameinfo results
#define EAI_NONAME      200    // no such name (or not numeric when asked)
#define EAI_SERVICE     201    // a service that is not a port number
#define EAI_FAIL        202    // the lookup failed (no DNS server, no answer)
#define EAI_MEMORY      203
#define EAI_FAMILY      204
// Never given; for programs that test them. ESP-IDF's numbers (its
// <sys/errno.h> has them for the kernel).
#ifndef EAI_AGAIN
#define EAI_AGAIN       2
#endif
#ifndef EAI_BADFLAGS
#define EAI_BADFLAGS    3
#endif
#ifndef EAI_SOCKTYPE
#define EAI_SOCKTYPE    10
#endif
#define EAI_OVERFLOW    208    // getnameinfo: a buffer too small
#define EAI_SYSTEM      209    // never given; for programs that test it

// getnameinfo flags
#define NI_MAXHOST      1025
#define NI_MAXSERV      32
#define NI_NUMERICHOST  0x01
#define NI_NUMERICSERV  0x02
#define NI_NOFQDN       0x04
#define NI_NAMEREQD     0x08
#define NI_DGRAM        0x10

int getaddrinfo(const char *node, const char *service, const struct addrinfo *hints,
                struct addrinfo **res);
void freeaddrinfo(struct addrinfo *res);
const char *gai_strerror(int code);
int getnameinfo(const struct sockaddr *addr, socklen_t addrlen, char *host, socklen_t hostlen,
                char *serv, socklen_t servlen, int flags);
struct hostent *gethostbyname(const char *name);

#ifdef __cplusplus
}
#endif
