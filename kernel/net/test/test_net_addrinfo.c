// Host unit tests for copying an addrinfo list into one block. Run with
// `make test` in kernel/. Uses the host's struct addrinfo: the copy is the
// same logic whatever the layout.
#ifndef ESP_PLATFORM
#define _POSIX_C_SOURCE 200809L   // the host's struct addrinfo under -std=c11
#endif
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include "net_addrinfo.h"

// A copy must point only inside its block.
static bool inside(const void *p, const void *block, size_t size)
{
    return (const char *)p >= (const char *)block && (const char *)p < (const char *)block + size;
}

static void test_empty(void)
{
    assert(net_addrinfo_size(NULL) == 0);
    char block[8];
    assert(net_addrinfo_copy(NULL, block) == NULL);
}

static void test_two_families(void)
{
    // As lwIP makes them: each address in a sockaddr_storage, ai_addrlen
    // that size; a canonical name on the first.
    struct sockaddr_storage st4 = { 0 }, st6 = { 0 };
    struct sockaddr_in *in = (struct sockaddr_in *)&st4;
    in->sin_family = AF_INET;
    in->sin_port = htons(80);
    in->sin_addr.s_addr = htonl(0x7f000001);
    struct sockaddr_in6 *in6 = (struct sockaddr_in6 *)&st6;
    in6->sin6_family = AF_INET6;
    in6->sin6_port = htons(443);
    in6->sin6_addr.s6_addr[15] = 1;
    char name[] = "example.org";
    struct addrinfo second = { .ai_family = AF_INET6, .ai_socktype = SOCK_STREAM,
                               .ai_addrlen = sizeof st6, .ai_addr = (struct sockaddr *)&st6 };
    struct addrinfo first = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM,
                              .ai_protocol = 6, .ai_addrlen = sizeof st4,
                              .ai_addr = (struct sockaddr *)&st4, .ai_canonname = name,
                              .ai_next = &second };

    size_t size = net_addrinfo_size(&first);
    assert(size >= 2 * sizeof(struct addrinfo) + sizeof *in + sizeof *in6 + sizeof name);
    void *block = malloc(size);
    memset(block, 0xee, size);
    struct addrinfo *copy = net_addrinfo_copy(&first, block);
    assert(copy == block);

    assert(copy->ai_family == AF_INET && copy->ai_socktype == SOCK_STREAM && copy->ai_protocol == 6);
    assert(copy->ai_addrlen == sizeof(struct sockaddr_in));   // its own size, not storage's
    assert(inside(copy->ai_addr, block, size));
    assert((uintptr_t)copy->ai_addr % 4 == 0);
    assert(memcmp(copy->ai_addr, in, sizeof *in) == 0);
    assert(inside(copy->ai_canonname, block, size));
    assert(strcmp(copy->ai_canonname, name) == 0);
    assert(copy->ai_canonname != name);

    struct addrinfo *next = copy->ai_next;
    assert(inside(next, block, size));
    assert(next->ai_family == AF_INET6);
    assert(next->ai_addrlen == sizeof(struct sockaddr_in6));
    assert(inside(next->ai_addr, block, size));
    assert((uintptr_t)next->ai_addr % 4 == 0);
    assert(memcmp(next->ai_addr, in6, sizeof *in6) == 0);
    assert(next->ai_canonname == NULL);
    assert(next->ai_next == NULL);

    // Nothing in the copy depends on the original.
    memset(&st4, 0, sizeof st4);
    name[0] = 'X';
    assert(((struct sockaddr_in *)copy->ai_addr)->sin_port == htons(80));
    assert(strcmp(copy->ai_canonname, "example.org") == 0);
    free(block);
}

static void test_no_address(void)
{
    struct addrinfo only = { .ai_family = AF_INET };
    size_t size = net_addrinfo_size(&only);
    assert(size == sizeof only);
    struct addrinfo block;
    struct addrinfo *copy = net_addrinfo_copy(&only, &block);
    assert(copy->ai_addr == NULL && copy->ai_addrlen == 0 && copy->ai_next == NULL);
}

int main(void)
{
    test_empty();
    test_two_families();
    test_no_address();
    printf("test_net_addrinfo: all passed\n");
    return 0;
}
