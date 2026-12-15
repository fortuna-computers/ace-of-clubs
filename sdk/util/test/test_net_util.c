// Host test for net_util: loopback only; the unroutable-address checks skip when the host
// has no route.
#include "net_util.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failed++; } } while (0)

static struct addrinfo *lookup(const char *host, int port)
{
    char service[8];
    snprintf(service, sizeof service, "%d", port);
    struct addrinfo hints = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM, .ai_flags = AI_NUMERICSERV }, *list;
    return getaddrinfo(host, service, &hints, &list) == 0 ? list : NULL;
}

int main(void)
{
    int port = 47100, lis = -1;
    for (; port < 47120 && lis < 0; port++) {
        lis = net_listen_tcp(port, 4);
        if (lis < 0)
            CHECK(errno == EADDRINUSE);
    }
    port--;
    CHECK(lis >= 0);
    CHECK((fcntl(lis, F_GETFL) & O_NONBLOCK) != 0);

    char ip[16];
    uint32_t addr = 0;
    CHECK(net_accept(lis, ip, &addr) == -1 && errno == EAGAIN);

    struct addrinfo *ai = lookup("127.0.0.1", port);
    CHECK(ai != NULL);
    int c = net_connect_to(ai, 2000, -1);
    CHECK(c >= 0);
    CHECK((fcntl(c, F_GETFL) & O_NONBLOCK) == 0);
    usleep(20000);
    int s = net_accept(lis, ip, &addr);
    CHECK(s >= 0);
    CHECK(strcmp(ip, "127.0.0.1") == 0);
    CHECK(addr == 0x7f000001u);
    CHECK((fcntl(s, F_GETFL) & O_NONBLOCK) != 0);
    close(s);
    close(c);
    close(lis);
    freeaddrinfo(ai);

    // the listener is closed now: nothing answers on that port
    ai = lookup("127.0.0.1", port);
    CHECK(net_connect_to(ai, 2000, -1) == -1 && errno == ECONNREFUSED);
    freeaddrinfo(ai);

    ai = lookup("10.255.255.1", 80);
    int pfd[2];
    CHECK(pipe(pfd) == 0);
    CHECK(write(pfd[1], "x", 1) == 1);
    int r = net_connect_to(ai, 2000, pfd[0]);
    if (r == -1 && (errno == ENETUNREACH || errno == EHOSTUNREACH)) {
        printf("note: no route to 10.255.255.1, cancel and timeout checks skipped\n");
    } else {
        CHECK(r == -1 && errno == ECANCELED);
        char b;
        CHECK(read(pfd[0], &b, 1) == 1);   // the byte was left unread
        uint32_t t0 = net_now_ms();
        r = net_connect_to(ai, 200, -1);
        CHECK(r == -1 && errno == ETIMEDOUT);
        uint32_t dt = net_now_ms() - t0;
        CHECK(dt >= 150 && dt < 1500);
    }
    freeaddrinfo(ai);

    uint32_t t = net_now_ms();
    usleep(20000);
    CHECK((int32_t)(net_now_ms() - t) >= 15);

    CHECK(net_set_blocking(pfd[0], false) == 0);
    CHECK((fcntl(pfd[0], F_GETFL) & O_NONBLOCK) != 0);
    CHECK(net_set_blocking(pfd[0], true) == 0);
    CHECK((fcntl(pfd[0], F_GETFL) & O_NONBLOCK) == 0);
    CHECK(net_set_blocking(-1, true) == -1);

    printf(failed ? "%d FAILED\n" : "all passed\n", failed);
    return failed != 0;
}
