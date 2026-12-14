// host: the addresses a name resolves to (task 8.4).
//
//   host NAME
//
// Two lookups, IPv4 then IPv6 (one AF_UNSPEC call would give lwIP's single
// preferred address). No reverse lookup: lwIP has none.
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>

// Print the distinct addresses of one family; the number printed, and the
// lookup's error code through *err.
static int lookup(const char *name, int family, int *err)
{
    struct addrinfo hints, *list;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = family;
    hints.ai_socktype = SOCK_STREAM;
    *err = getaddrinfo(name, NULL, &hints, &list);
    if (*err != 0)
        return 0;
    int printed = 0;
    for (const struct addrinfo *ai = list; ai != NULL; ai = ai->ai_next) {
        char text[INET6_ADDRSTRLEN];
        const void *addr = family == AF_INET ? (const void *)&((const struct sockaddr_in *)ai->ai_addr)->sin_addr
                                             : (const void *)&((const struct sockaddr_in6 *)ai->ai_addr)->sin6_addr;
        if (inet_ntop(family, addr, text, sizeof text) == NULL)
            continue;
        printf("%s has %saddress %s\n", name, family == AF_INET ? "" : "IPv6 ", text);
        printed++;
    }
    freeaddrinfo(list);
    return printed;
}

int main(int argc, char **argv)
{
    if (argc != 2 || argv[1][0] == '-') {
        fprintf(stderr, "usage: host name\n");
        return 2;
    }
    int err4, err6;
    int n = lookup(argv[1], AF_INET, &err4);
    n += lookup(argv[1], AF_INET6, &err6);
    if (n == 0) {
        fprintf(stderr, "host: %s: %s\n", argv[1], gai_strerror(err4 != 0 ? err4 : err6));
        return 1;
    }
    return 0;
}
