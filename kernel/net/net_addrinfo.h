// Copying an addrinfo list into one block (net_getaddrinfo): plain C, so
// it runs in host tests with the host's struct addrinfo. Private to net.
#pragma once

#include <stddef.h>

struct addrinfo;

// Bytes of one block holding a copy of list: the entries, then their
// addresses, then their canonical names.
size_t net_addrinfo_size(const struct addrinfo *list);

// Copy list into block (net_addrinfo_size bytes, aligned for a pointer).
// Every pointer in the copy points into block, and each ai_addrlen is its
// family's address size (lwIP gives sockaddr_storage's). Returns the
// copy's head (block), or NULL for an empty list.
struct addrinfo *net_addrinfo_copy(const struct addrinfo *list, void *block);
