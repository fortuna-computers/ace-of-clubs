// Copying an addrinfo list into one block. See net_addrinfo.h.
#ifndef ESP_PLATFORM
#define _POSIX_C_SOURCE 200809L   // the host's struct addrinfo under -std=c11
#endif
#include "net_addrinfo.h"

#include <stdint.h>
#include <string.h>

#ifdef ESP_PLATFORM
#include "lwip/netdb.h"
#else
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

// Keeps every address in the block aligned for its 32-bit fields.
static size_t round_up(size_t n)
{
    return (n + sizeof(uint32_t) - 1) & ~(sizeof(uint32_t) - 1);
}

// The address's own size: lwIP's ai_addrlen is sockaddr_storage's, which
// its own bind() and connect() refuse.
static size_t addr_size(const struct addrinfo *ai)
{
    if (ai->ai_addr == NULL)
        return 0;
    switch (ai->ai_addr->sa_family) {
    case AF_INET:  return sizeof(struct sockaddr_in);
    case AF_INET6: return sizeof(struct sockaddr_in6);
    default:       return ai->ai_addrlen;
    }
}

size_t net_addrinfo_size(const struct addrinfo *list)
{
    size_t size = 0;
    for (const struct addrinfo *ai = list; ai != NULL; ai = ai->ai_next) {
        size += sizeof *ai + round_up(addr_size(ai));
        if (ai->ai_canonname != NULL)
            size += strlen(ai->ai_canonname) + 1;
    }
    return size;
}

struct addrinfo *net_addrinfo_copy(const struct addrinfo *list, void *block)
{
    size_t count = 0, addr_bytes = 0;
    for (const struct addrinfo *ai = list; ai != NULL; ai = ai->ai_next) {
        count++;
        addr_bytes += round_up(addr_size(ai));
    }
    if (count == 0)
        return NULL;
    struct addrinfo *out = block;
    char *addrs = (char *)(out + count);
    char *names = addrs + addr_bytes;
    size_t i = 0;
    for (const struct addrinfo *ai = list; ai != NULL; ai = ai->ai_next, i++) {
        struct addrinfo *o = &out[i];
        *o = *ai;
        size_t len = addr_size(ai);
        o->ai_addrlen = (socklen_t)len;
        o->ai_addr = NULL;
        if (ai->ai_addr != NULL) {
            memcpy(addrs, ai->ai_addr, len);
            o->ai_addr = (struct sockaddr *)(void *)addrs;
            addrs += round_up(len);
        }
        if (ai->ai_canonname != NULL) {
            strcpy(names, ai->ai_canonname);
            o->ai_canonname = names;
            names += strlen(names) + 1;
        }
        o->ai_next = i + 1 < count ? &out[i + 1] : NULL;
    }
    return out;
}
