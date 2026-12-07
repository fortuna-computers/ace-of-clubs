// socktest: checks sockets (task 8.8) on loopback, so no network is
// needed: TCP and UDP on 127.0.0.1 and ::1, a raw ICMP echo, non-blocking
// calls and timeouts, poll and select with sockets and pipes, a process
// killed while blocked, a socket as a child's stdin and stdout, the
// system's socket limit, the resolver and address text, bad uses, and
// fcntl, dup and dup2. Prints one line per failed check and a summary.
//
// Modes for sock.t and for trying by hand:
//   socktest accept          wait forever in accept() (prints "waiting")
//   socktest recv            wait forever in recv() (prints "waiting")
//   socktest fill            open sockets until a limit (for the limit check)
//   socktest hold N          hold N loopback TCP connections until killed
//                            (to measure their memory from kshell)
//   socktest resolve NAME    print NAME's addresses (needs Wi-Fi for names)
//   socktest get HOST PORT [PATH]   plain HTTP GET, prints the reply's first lines
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

static int failed, passed;

#define CHECK(cond) do {                                                    \
        if (cond) {                                                         \
            passed++;                                                       \
        } else {                                                            \
            failed++;                                                       \
            fprintf(stderr, "FAIL line %d: %s (errno %d %s)\n", __LINE__,   \
                    #cond, errno, strerror(errno));                         \
        }                                                                   \
    } while (0)

#define KILL_PORT 7701   // the accept mode's; bound again after the kill

static long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static struct sockaddr_in loopback4(int port)
{
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(port) };
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    return a;
}

// A listening TCP socket on 127.0.0.1 at a port of the system's choice,
// which goes in *port.
static int listener4(int *port)
{
    int s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = loopback4(0);
    if (s < 0 || bind(s, (struct sockaddr *)&a, sizeof a) != 0 || listen(s, 4) != 0)
        return -1;
    socklen_t len = sizeof a;
    if (getsockname(s, (struct sockaddr *)&a, &len) != 0)
        return -1;
    *port = ntohs(a.sin_port);
    return s;
}

// A connected pair on 127.0.0.1: *a the client, *b the accepted end.
static bool tcp_pair(int *a, int *b)
{
    int port;
    int l = listener4(&port);
    if (l < 0)
        return false;
    struct sockaddr_in to = loopback4(port);
    *a = socket(AF_INET, SOCK_STREAM, 0);
    bool ok = *a >= 0 && connect(*a, (struct sockaddr *)&to, sizeof to) == 0
              && (*b = accept(l, NULL, NULL)) >= 0;
    close(l);
    return ok;
}

static void test_tcp(void)
{
    int port;
    int l = listener4(&port);
    CHECK(l >= 0);
    CHECK(port != 0);
    int one = 1;
    CHECK(setsockopt(l, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one) == 0);

    // sizeof(struct sockaddr_storage) as the length works too (lwIP alone
    // wants the exact size).
    struct sockaddr_storage to_any = { 0 };
    struct sockaddr_in to = loopback4(port);
    memcpy(&to_any, &to, sizeof to);
    int c = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(c >= 0);
    CHECK(connect(c, (struct sockaddr *)&to_any, sizeof to_any) == 0);
    struct sockaddr_in peer;
    socklen_t len = sizeof peer;
    int s = accept(l, (struct sockaddr *)&peer, &len);
    CHECK(s >= 0);
    CHECK(len == sizeof peer && peer.sin_family == AF_INET
          && peer.sin_addr.s_addr == htonl(INADDR_LOOPBACK));
    len = sizeof peer;
    CHECK(getpeername(c, (struct sockaddr *)&peer, &len) == 0 && ntohs(peer.sin_port) == port);
    CHECK(setsockopt(c, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one) == 0);
    int type = 0;
    len = sizeof type;
    CHECK(getsockopt(c, SOL_SOCKET, SO_TYPE, &type, &len) == 0 && type == SOCK_STREAM);

    char buf[64];
    CHECK(send(c, "hello", 5, 0) == 5);
    CHECK(recv(s, buf, 5, MSG_WAITALL) == 5 && memcmp(buf, "hello", 5) == 0);
    CHECK(write(s, "back", 4) == 4);
    CHECK(read(c, buf, sizeof buf) == 4 && memcmp(buf, "back", 4) == 0);

    // MSG_PEEK leaves the bytes; MSG_WAITALL gathers both writes.
    CHECK(send(s, "ab", 2, 0) == 2);
    CHECK(send(s, "cd", 2, 0) == 2);
    usleep(20000);
    CHECK(recv(c, buf, 1, MSG_PEEK) == 1 && buf[0] == 'a');
    CHECK(recv(c, buf, 4, MSG_WAITALL) == 4 && memcmp(buf, "abcd", 4) == 0);

    // shutdown(SHUT_WR): the peer reads the end, and can still send.
    CHECK(shutdown(c, SHUT_WR) == 0);
    CHECK(recv(s, buf, sizeof buf, 0) == 0);
    CHECK(send(s, "late", 4, 0) == 4);
    CHECK(recv(c, buf, sizeof buf, 0) == 4);

    // close: the peer reads the end; then writes fail with no SIGPIPE.
    CHECK(close(s) == 0);
    CHECK(recv(c, buf, sizeof buf, 0) == 0);
    ssize_t n = 0;
    for (int i = 0; i < 20 && n >= 0; i++) {   // the first may go before the reset
        n = write(c, "x", 1);
        usleep(10000);
    }
    CHECK(n < 0 && (errno == EPIPE || errno == ECONNRESET || errno == ENOTCONN));
    CHECK(close(c) == 0);
    CHECK(close(l) == 0);
}

// The large transfer's writer: 64 KB plus a bit, in odd pieces.
#define BIG (64 * 1024 + 123)

static void *big_writer(void *arg)
{
    int s = *(int *)arg;
    static unsigned char out[4096];
    size_t sent = 0;
    while (sent < BIG) {
        size_t piece = BIG - sent < 1500 ? BIG - sent : 1500;
        for (size_t i = 0; i < piece; i++)
            out[i] = (unsigned char)((sent + i) * 7);
        ssize_t n = send(s, out, piece, 0);
        if (n != (ssize_t)piece)
            return (void *)1;
        sent += piece;
    }
    close(s);
    return NULL;
}

static void test_big_transfer(void)
{
    int a, b;
    CHECK(tcp_pair(&a, &b));
    pthread_t t;
    CHECK(pthread_create(&t, NULL, big_writer, &b) == 0);
    static unsigned char in[3000];
    size_t got = 0;
    bool same = true;
    long start = now_ms();
    for (;;) {
        ssize_t n = read(a, in, sizeof in);
        if (n <= 0)
            break;
        for (ssize_t i = 0; i < n; i++)
            same = same && in[i] == (unsigned char)((got + (size_t)i) * 7);
        got += (size_t)n;
    }
    long took = now_ms() - start;
    void *result;
    CHECK(pthread_join(t, &result) == 0 && result == NULL);
    CHECK(got == BIG);
    CHECK(same);
    printf("socktest: %d bytes over loopback in %ld ms\n", BIG, took);
    close(a);
}

static void test_refused_and_nonblocking_connect(void)
{
    int port;
    int l = listener4(&port);
    close(l);   // nobody there now
    struct sockaddr_in to = loopback4(port);
    int c = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(connect(c, (struct sockaddr *)&to, sizeof to) == -1 && errno == ECONNREFUSED);
    close(c);

    l = listener4(&port);
    to = loopback4(port);
    c = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
    CHECK(c >= 0);
    int r = connect(c, (struct sockaddr *)&to, sizeof to);
    CHECK(r == 0 || (r == -1 && errno == EINPROGRESS));
    struct pollfd p = { .fd = c, .events = POLLOUT };
    CHECK(poll(&p, 1, 1000) == 1 && (p.revents & POLLOUT));
    int err = -1;
    socklen_t len = sizeof err;
    CHECK(getsockopt(c, SOL_SOCKET, SO_ERROR, &err, &len) == 0 && err == 0);
    int s = accept(l, NULL, NULL);
    CHECK(s >= 0);
    close(s);
    close(c);
    close(l);
}

static void test_udp(int family)
{
    struct sockaddr_storage at = { 0 };
    socklen_t alen;
    if (family == AF_INET) {
        struct sockaddr_in a = loopback4(0);
        memcpy(&at, &a, sizeof a);
        alen = sizeof a;
    } else {
        struct sockaddr_in6 a = { .sin6_family = AF_INET6, .sin6_addr = in6addr_loopback };
        memcpy(&at, &a, sizeof a);
        alen = sizeof a;
    }
    int r = socket(family, SOCK_DGRAM, 0);
    int w = socket(family, SOCK_DGRAM, 0);
    CHECK(r >= 0 && w >= 0);
    CHECK(bind(r, (struct sockaddr *)&at, alen) == 0);
    socklen_t len = sizeof at;
    CHECK(getsockname(r, (struct sockaddr *)&at, &len) == 0 && len == alen);

    // Datagram boundaries are kept.
    CHECK(sendto(w, "one", 3, 0, (struct sockaddr *)&at, alen) == 3);
    CHECK(sendto(w, "second", 6, 0, (struct sockaddr *)&at, alen) == 6);
    char buf[32];
    struct sockaddr_storage from;
    len = sizeof from;
    CHECK(recvfrom(r, buf, sizeof buf, 0, (struct sockaddr *)&from, &len) == 3
          && memcmp(buf, "one", 3) == 0);
    CHECK(len == alen && from.ss_family == family);
    CHECK(recvfrom(r, buf, sizeof buf, 0, NULL, NULL) == 6 && memcmp(buf, "second", 6) == 0);

    // A connected UDP socket: send and recv; the reply goes to the sender.
    CHECK(connect(w, (struct sockaddr *)&at, alen) == 0);
    CHECK(send(w, "conn", 4, 0) == 4);
    len = sizeof from;
    CHECK(recvfrom(r, buf, sizeof buf, 0, (struct sockaddr *)&from, &len) == 4);
    CHECK(sendto(r, "reply", 5, 0, (struct sockaddr *)&from, len) == 5);
    CHECK(recv(w, buf, sizeof buf, 0) == 5 && memcmp(buf, "reply", 5) == 0);

    // sendmsg/recvmsg with two pieces.
    struct iovec out[2] = { { "ms", 2 }, { "g!", 2 } };
    struct msghdr m = { .msg_iov = out, .msg_iovlen = 2 };
    CHECK(sendmsg(w, &m, 0) == 4);
    char in1[1], in2[8];
    struct iovec iv[2] = { { in1, 1 }, { in2, sizeof in2 } };
    struct msghdr rm = { .msg_name = &from, .msg_namelen = sizeof from, .msg_iov = iv,
                         .msg_iovlen = 2 };
    CHECK(recvmsg(r, &rm, 0) == 4 && in1[0] == 'm' && memcmp(in2, "sg!", 3) == 0);
    close(r);
    close(w);
}

static void test_tcp6(void)
{
    int l = socket(AF_INET6, SOCK_STREAM, 0);
    struct sockaddr_in6 a = { .sin6_family = AF_INET6, .sin6_addr = in6addr_loopback };
    CHECK(l >= 0);
    CHECK(bind(l, (struct sockaddr *)&a, sizeof a) == 0 && listen(l, 1) == 0);
    socklen_t len = sizeof a;
    CHECK(getsockname(l, (struct sockaddr *)&a, &len) == 0 && a.sin6_port != 0);
    int c = socket(AF_INET6, SOCK_STREAM, 0);
    CHECK(connect(c, (struct sockaddr *)&a, sizeof a) == 0);
    int s = accept(l, NULL, NULL);
    CHECK(s >= 0);
    char buf[8];
    CHECK(send(c, "six", 3, 0) == 3 && recv(s, buf, sizeof buf, 0) == 3);
    close(s);
    close(c);
    close(l);
}

static uint16_t checksum(const void *data, size_t len)
{
    const uint8_t *p = data;
    uint32_t sum = 0;
    for (size_t i = 0; i + 1 < len; i += 2)
        sum += (uint32_t)(p[i] << 8 | p[i + 1]);
    if (len & 1)
        sum += (uint32_t)p[len - 1] << 8;
    while (sum >> 16)
        sum = (sum & 0xffff) + (sum >> 16);
    return htons((uint16_t)~sum);
}

// An ICMP echo to 127.0.0.1 through a raw socket gets lwIP's reply (the
// request itself may come back first: a raw socket sees every ICMP packet).
static void test_raw_icmp(void)
{
    int s = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
    CHECK(s >= 0);
    if (s < 0)
        return;
    uint8_t echo[16] = { 8, 0, 0, 0, 0x12, 0x34, 0, 1, 'p', 'i', 'n', 'g' };
    uint16_t sum = checksum(echo, sizeof echo);
    memcpy(echo + 2, &sum, 2);
    struct sockaddr_in to = loopback4(0);
    CHECK(sendto(s, echo, sizeof echo, 0, (struct sockaddr *)&to, sizeof to) == sizeof echo);
    struct timeval tv = { .tv_sec = 1 };
    CHECK(setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv) == 0);
    bool reply = false;
    for (int i = 0; i < 4 && !reply; i++) {
        uint8_t in[128];
        ssize_t n = recv(s, in, sizeof in, 0);
        if (n < 0)
            break;
        size_t ip = (size_t)(in[0] & 0x0f) * 4;   // raw IPv4 comes with its header
        reply = (size_t)n >= ip + 8 && in[ip] == 0 && in[ip + 4] == 0x12 && in[ip + 5] == 0x34;
    }
    CHECK(reply);
    close(s);
}

static void test_nonblocking(void)
{
    int a, b;
    CHECK(tcp_pair(&a, &b));
    char buf[16];
    CHECK(fcntl(a, F_GETFL) == O_RDWR);
    CHECK(fcntl(a, F_SETFL, O_NONBLOCK) == 0);
    CHECK(fcntl(a, F_GETFL) == (O_RDWR | O_NONBLOCK));
    CHECK(recv(a, buf, sizeof buf, 0) == -1 && errno == EAGAIN);
    CHECK(read(a, buf, sizeof buf) == -1 && errno == EAGAIN);
    CHECK(fcntl(a, F_SETFL, 0) == 0);
    int on = 1, off = 0;
    CHECK(ioctl(a, FIONBIO, &on) == 0);
    CHECK(fcntl(a, F_GETFL) & O_NONBLOCK);
    CHECK(recv(a, buf, sizeof buf, 0) == -1 && errno == EAGAIN);
    CHECK(ioctl(a, FIONBIO, &off) == 0);
    CHECK(recv(a, buf, sizeof buf, MSG_DONTWAIT) == -1 && errno == EAGAIN);

    int waiting = -1;
    CHECK(ioctl(a, FIONREAD, &waiting) == 0 && waiting == 0);
    CHECK(send(b, "12345", 5, 0) == 5);
    usleep(20000);
    CHECK(ioctl(a, FIONREAD, &waiting) == 0 && waiting == 5);
    CHECK(recv(a, buf, sizeof buf, 0) == 5);

    // A receive timeout: EAGAIN after about that long.
    struct timeval tv = { .tv_usec = 200000 }, got;
    socklen_t len = sizeof got;
    CHECK(setsockopt(a, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv) == 0);
    CHECK(getsockopt(a, SOL_SOCKET, SO_RCVTIMEO, &got, &len) == 0 && got.tv_sec == 0
          && got.tv_usec == 200000);
    long start = now_ms();
    CHECK(recv(a, buf, sizeof buf, 0) == -1 && errno == EAGAIN);
    long waited = now_ms() - start;
    CHECK(waited >= 200 && waited < 600);
    if (waited < 200 || waited >= 600)
        fprintf(stderr, "  SO_RCVTIMEO 200 ms waited %ld ms\n", waited);
    close(a);
    close(b);

    int s = socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    CHECK(s >= 0 && (fcntl(s, F_GETFL) & O_NONBLOCK));
    struct sockaddr_in at = loopback4(0);
    CHECK(bind(s, (struct sockaddr *)&at, sizeof at) == 0);
    CHECK(recv(s, buf, sizeof buf, 0) == -1 && errno == EAGAIN);
    close(s);
}

static void *later_write(void *arg)
{
    int fd = *(int *)arg;
    usleep(100000);
    write(fd, "!", 1);
    return NULL;
}

// poll() and select() with a socket and a pipe: each wakes them.
static void test_poll(void)
{
    int a, b, p[2];
    CHECK(tcp_pair(&a, &b));
    CHECK(pipe(p) == 0);
    struct pollfd fds[2] = { { .fd = a, .events = POLLIN }, { .fd = p[0], .events = POLLIN } };
    long start = now_ms();
    CHECK(poll(fds, 2, 50) == 0);
    long waited = now_ms() - start;
    CHECK(waited >= 50 && waited < 300);

    pthread_t t;
    CHECK(pthread_create(&t, NULL, later_write, &p[1]) == 0);
    CHECK(poll(fds, 2, 2000) == 1 && fds[1].revents == POLLIN && fds[0].revents == 0);
    pthread_join(t, NULL);
    char c;
    CHECK(read(p[0], &c, 1) == 1);

    CHECK(pthread_create(&t, NULL, later_write, &b) == 0);
    start = now_ms();
    CHECK(poll(fds, 2, 2000) == 1 && (fds[0].revents & POLLIN) && fds[1].revents == 0);
    waited = now_ms() - start;
    CHECK(waited < 400);
    pthread_join(t, NULL);
    CHECK(read(a, &c, 1) == 1);

    fd_set rd, wr;
    FD_ZERO(&rd);
    FD_ZERO(&wr);
    FD_SET(a, &rd);
    FD_SET(a, &wr);
    FD_SET(p[0], &rd);
    struct timeval tv = { .tv_sec = 1 };
    CHECK(select(16, &rd, &wr, NULL, &tv) == 1 && FD_ISSET(a, &wr) && !FD_ISSET(a, &rd));
    CHECK(send(b, "x", 1, 0) == 1);
    FD_ZERO(&rd);
    FD_SET(a, &rd);
    CHECK(select(a + 1, &rd, NULL, NULL, &tv) == 1 && FD_ISSET(a, &rd));
    close(a);
    close(b);
    close(p[0]);
    close(p[1]);
}

static int spawn_self(char *const argv[], const posix_spawn_file_actions_t *fa)
{
    pid_t pid;
    return posix_spawn(&pid, "/sys/tests/socktest", fa, NULL, argv, environ) == 0 ? pid : -1;
}

// The child prints "waiting" when blocked: read it from a pipe on its
// stdout, so the kill comes while it waits.
static int spawn_waiting(const char *mode)
{
    int p[2];
    if (pipe(p) != 0)
        return -1;
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, p[1], 1);
    char *argv[] = { "socktest", (char *)mode, NULL };
    int pid = spawn_self(argv, &fa);
    posix_spawn_file_actions_destroy(&fa);
    close(p[1]);
    char buf[16];
    ssize_t n = read(p[0], buf, sizeof buf);
    close(p[0]);
    return n > 0 ? pid : -1;
}

// Killed while blocked, a process ends at once, and its sockets go with it.
static void test_killed_while_blocked(const char *mode, int sig, int code)
{
    int pid = spawn_waiting(mode);
    CHECK(pid > 0);
    usleep(100000);
    long start = now_ms();
    CHECK(kill(pid, sig) == 0);
    int status = 0;
    CHECK(waitpid(pid, &status, 0) == pid);
    long took = now_ms() - start;
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == code);
    CHECK(took < 300);
    if (took >= 300)
        fprintf(stderr, "  %s: killed after %ld ms\n", mode, took);
}

static int child_accept(void)
{
    int l = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = loopback4(KILL_PORT);
    if (l < 0 || bind(l, (struct sockaddr *)&a, sizeof a) != 0 || listen(l, 1) != 0)
        return 1;
    printf("waiting\n");
    fflush(stdout);
    accept(l, NULL, NULL);
    return 2;
}

static int child_recv(void)
{
    int a, b;
    if (!tcp_pair(&a, &b))
        return 1;
    printf("waiting\n");
    fflush(stdout);
    char c;
    recv(a, &c, 1, 0);
    return 2;
}

static void test_kills(void)
{
    test_killed_while_blocked("accept", SIGKILL, 137);
    test_killed_while_blocked("recv", SIGTERM, 143);
    // The killed listener's port is free again.
    int l = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = loopback4(KILL_PORT);
    CHECK(bind(l, (struct sockaddr *)&a, sizeof a) == 0);
    close(l);
}

// /sys/tests/upper with a socket as its stdin and stdout.
static void test_spawn_stdio(void)
{
    int a, b;
    CHECK(tcp_pair(&a, &b));
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, a, 0);
    posix_spawn_file_actions_adddup2(&fa, a, 1);
    char *argv[] = { "upper", NULL };
    pid_t pid;
    CHECK(posix_spawn(&pid, "/sys/tests/upper", &fa, NULL, argv, environ) == 0);
    posix_spawn_file_actions_destroy(&fa);
    close(a);   // the child holds it now
    CHECK(send(b, "over a socket\n", 14, 0) == 14);
    CHECK(shutdown(b, SHUT_WR) == 0);
    char buf[32];
    CHECK(recv(b, buf, 14, MSG_WAITALL) == 14 && memcmp(buf, "OVER A SOCKET\n", 14) == 0);
    int status;
    CHECK(waitpid(pid, &status, 0) == pid && WEXITSTATUS(status) == 0);
    CHECK(recv(b, buf, sizeof buf, 0) == 0);   // the child's end closed with it
    close(b);
}

// 16 sockets in the system, 16 fds per process: a chain of processes opens
// sockets until one sees the system's limit (ENFILE). Exit codes carry the
// result.
static void test_limit(void)
{
    char *argv[] = { "socktest", "fill", NULL };
    int pid = spawn_self(argv, NULL);
    CHECK(pid > 0);
    int status = 0;
    CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    if (WEXITSTATUS(status) != 0)
        fprintf(stderr, "  fill: exit %d\n", WEXITSTATUS(status));
    // All closed with their processes.
    int s = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(s >= 0);
    close(s);
}

static int child_fill(void)
{
    for (int i = 0;; i++) {
        if (socket(AF_INET, SOCK_DGRAM, 0) >= 0)
            continue;
        if (errno == ENFILE)
            return 0;
        if (errno != EMFILE || i == 0)
            return 10 + errno % 100;
        char *argv[] = { "socktest", "fill", NULL };
        int pid = spawn_self(argv, NULL);
        int status = 0;
        if (pid < 0 || waitpid(pid, &status, 0) != pid)
            return 9;
        return WEXITSTATUS(status);
    }
}

static void test_resolver(void)
{
    struct addrinfo hints = { .ai_socktype = SOCK_STREAM }, *res = NULL;
    CHECK(getaddrinfo("127.0.0.1", "80", &hints, &res) == 0 && res != NULL);
    if (res != NULL) {
        struct sockaddr_in *in = (struct sockaddr_in *)res->ai_addr;
        CHECK(res->ai_family == AF_INET && res->ai_socktype == SOCK_STREAM);
        CHECK(res->ai_addrlen == sizeof(struct sockaddr_in));
        CHECK(in->sin_port == htons(80) && in->sin_addr.s_addr == htonl(INADDR_LOOPBACK));
        CHECK(res->ai_next == NULL);
        freeaddrinfo(res);
    }
    res = NULL;
    CHECK(getaddrinfo("::1", "8080", NULL, &res) == 0 && res != NULL);
    if (res != NULL) {
        struct sockaddr_in6 *in6 = (struct sockaddr_in6 *)res->ai_addr;
        CHECK(res->ai_family == AF_INET6 && res->ai_addrlen == sizeof *in6);
        CHECK(IN6_IS_ADDR_LOOPBACK(&in6->sin6_addr) && in6->sin6_port == htons(8080));
        freeaddrinfo(res);
    }
    res = NULL;
    hints = (struct addrinfo){ .ai_family = AF_INET, .ai_flags = AI_CANONNAME };
    CHECK(getaddrinfo("localhost", NULL, &hints, &res) == 0 && res != NULL);
    if (res != NULL) {
        CHECK(((struct sockaddr_in *)res->ai_addr)->sin_addr.s_addr == htonl(INADDR_LOOPBACK));
        CHECK(res->ai_canonname != NULL && strcmp(res->ai_canonname, "localhost") == 0);
        freeaddrinfo(res);
    }
    res = NULL;
    hints = (struct addrinfo){ .ai_family = AF_INET, .ai_flags = AI_PASSIVE };
    CHECK(getaddrinfo(NULL, "7", &hints, &res) == 0 && res != NULL);
    if (res != NULL) {
        CHECK(((struct sockaddr_in *)res->ai_addr)->sin_addr.s_addr == htonl(INADDR_ANY));
        freeaddrinfo(res);
    }
    res = NULL;
    hints = (struct addrinfo){ .ai_flags = AI_NUMERICHOST };
    CHECK(getaddrinfo("not.an.address", NULL, &hints, &res) == EAI_NONAME && res == NULL);
    CHECK(getaddrinfo("127.0.0.1", "http", NULL, &res) == EAI_SERVICE);
    hints = (struct addrinfo){ .ai_family = 77 };
    CHECK(getaddrinfo("127.0.0.1", NULL, &hints, &res) == EAI_FAMILY);
    CHECK(strcmp(gai_strerror(EAI_NONAME), "Name or service not known") == 0);
    CHECK(gai_strerror(12345) != NULL);

    struct sockaddr_in a = loopback4(443);
    char host[NI_MAXHOST], serv[NI_MAXSERV];
    CHECK(getnameinfo((struct sockaddr *)&a, sizeof a, host, sizeof host, serv, sizeof serv,
                      NI_NUMERICHOST | NI_NUMERICSERV) == 0);
    CHECK(strcmp(host, "127.0.0.1") == 0 && strcmp(serv, "443") == 0);
    CHECK(getnameinfo((struct sockaddr *)&a, sizeof a, host, 4, NULL, 0, 0) == EAI_OVERFLOW);
    CHECK(getnameinfo((struct sockaddr *)&a, sizeof a, host, sizeof host, NULL, 0, NI_NAMEREQD)
          == EAI_NONAME);
    struct sockaddr_in6 a6 = { .sin6_family = AF_INET6, .sin6_addr = in6addr_loopback };
    CHECK(getnameinfo((struct sockaddr *)&a6, sizeof a6, host, sizeof host, NULL, 0, 0) == 0
          && strcmp(host, "::1") == 0);

    struct hostent *h = gethostbyname("10.1.2.3");
    CHECK(h != NULL && h->h_addrtype == AF_INET && h->h_length == 4);
    if (h != NULL)
        CHECK(memcmp(h->h_addr_list[0], "\x0a\x01\x02\x03", 4) == 0 && h->h_addr_list[1] == NULL);
}

static void test_addresses(void)
{
    struct in_addr in;
    struct in6_addr in6;
    char text[INET6_ADDRSTRLEN];
    CHECK(inet_pton(AF_INET, "192.168.1.20", &in) == 1 && in.s_addr == htonl(0xc0a80114));
    CHECK(inet_ntop(AF_INET, &in, text, sizeof text) == text && strcmp(text, "192.168.1.20") == 0);
    CHECK(inet_pton(AF_INET, "192.168.1", &in) == 0);
    CHECK(inet_pton(AF_INET, "300.1.1.1", &in) == 0);
    CHECK(inet_pton(AF_INET6, "fe80::1:2", &in6) == 1 && in6.s6_addr[0] == 0xfe && in6.s6_addr[15] == 2);
    CHECK(inet_ntop(AF_INET6, &in6, text, sizeof text) != NULL && strcmp(text, "fe80::1:2") == 0);
    CHECK(inet_pton(AF_INET6, "fe80:::1", &in6) == 0);
    CHECK(inet_pton(99, "1.2.3.4", &in) == -1 && errno == EAFNOSUPPORT);
    CHECK(inet_ntop(AF_INET, &in, text, 4) == NULL && errno == ENOSPC);
    CHECK(inet_addr("10.0.0.1") == htonl(0x0a000001));
    CHECK(inet_addr("nonsense") == INADDR_NONE);
    CHECK(inet_aton("10.1", &in) == 1 && in.s_addr == htonl(0x0a000001));
    CHECK(inet_aton("x", &in) == 0);
    in.s_addr = htonl(0x7f000001);
    CHECK(strcmp(inet_ntoa(in), "127.0.0.1") == 0);
}

static void test_bad_use(void)
{
    int p[2];
    CHECK(pipe(p) == 0);
    char buf[4];
    CHECK(send(p[1], "x", 1, 0) == -1 && errno == ENOTSOCK);
    CHECK(recv(p[0], buf, 1, 0) == -1 && errno == ENOTSOCK);
    CHECK(listen(p[0], 1) == -1 && errno == ENOTSOCK);
    close(p[0]);
    close(p[1]);
    CHECK(recv(15, buf, 1, 0) == -1 && errno == EBADF);
    CHECK(accept(-1, NULL, NULL) == -1 && errno == EBADF);
    CHECK(socket(1 /* AF_UNIX */, SOCK_STREAM, 0) == -1 && errno == EAFNOSUPPORT);
    int s = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(lseek(s, 0, SEEK_SET) == -1 && errno == ESPIPE);
    struct stat st;
    CHECK(fstat(s, &st) == 0 && S_ISSOCK(st.st_mode));
    CHECK(!isatty(s));
    struct sockaddr_in a = loopback4(0);
    CHECK(bind(s, (struct sockaddr *)&a, 3) == -1 && errno == EINVAL);
    CHECK(ioctl(s, TIOCGWINSZ, buf) == -1 && errno == ENOTTY);
    close(s);
}

static void test_fcntl_dup(void)
{
    int p[2];
    CHECK(pipe(p) == 0);
    FILE *tmp = tmpfile();
    int f = tmp != NULL ? fileno(tmp) : -1;
    CHECK(f >= 0);
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    CHECK(s >= 0);

    // F_DUPFD: the lowest free fd at or above the argument.
    int d = fcntl(p[1], F_DUPFD, 10);
    CHECK(d >= 10);
    CHECK(write(d, "a", 1) == 1);
    char c;
    CHECK(read(p[0], &c, 1) == 1 && c == 'a');
    close(d);
    CHECK(fcntl(p[0], F_GETFD) == 0);
    CHECK(fcntl(p[0], F_SETFD, FD_CLOEXEC) == 0);
    CHECK(fcntl(p[0], F_SETFL, O_NONBLOCK) == 0);   // accepted, kept only by queues and sockets
    CHECK(fcntl(f, F_GETFL) == O_RDWR);
    CHECK(fcntl(f, 9999) == -1 && errno == EINVAL);
    CHECK(fcntl(99, F_GETFL) == -1 && errno == EBADF);
    CHECK(fcntl(p[0], F_DUPFD, 99) == -1 && errno == EINVAL);

    // dup: the lowest free fd, sharing the file.
    d = dup(f);
    CHECK(d >= 0 && d != f);
    CHECK(write(d, "xyz", 3) == 3);
    CHECK(lseek(f, 0, SEEK_CUR) == 3);   // one file, one position
    close(d);
    d = dup(s);
    CHECK(d >= 0);
    close(s);   // the socket stays open while d holds it
    struct sockaddr_in a = loopback4(0);
    CHECK(bind(d, (struct sockaddr *)&a, sizeof a) == 0);
    close(d);

    // dup2: onto an open fd closes it first; onto itself changes nothing.
    int q[2];
    CHECK(pipe(q) == 0);
    CHECK(dup2(p[1], q[1]) == q[1]);
    CHECK(read(q[0], &c, 1) == 0);   // q's write end really closed: end of file
    CHECK(write(q[1], "b", 1) == 1 && read(p[0], &c, 1) == 1 && c == 'b');
    CHECK(dup2(q[1], q[1]) == q[1]);
    CHECK(dup2(99, q[1]) == -1 && errno == EBADF);
    CHECK(dup2(q[1], 99) == -1 && errno == EBADF);
    CHECK(dup2(14, 13) == -1 && errno == EBADF);   // not open
    close(q[0]);
    close(q[1]);
    CHECK(dup(99) == -1 && errno == EBADF);

    // dup2 onto stdout: printf follows (after a flush), and back again.
    fflush(stdout);
    int saved = dup(1);
    CHECK(dup2(p[1], 1) == 1);
    printf("redirected\n");
    fflush(stdout);
    CHECK(dup2(saved, 1) == 1);
    close(saved);
    char buf[32] = { 0 };
    CHECK(read(p[0], buf, sizeof buf) == 11 && strcmp(buf, "redirected\n") == 0);
    close(p[0]);
    close(p[1]);
    fclose(tmp);
}

static int hold(int n)
{
    for (int i = 0; i < n; i++) {
        int a, b;
        if (!tcp_pair(&a, &b)) {
            printf("connection %d: %s\n", i + 1, strerror(errno));
            return 1;
        }
    }
    printf("holding %d connections\n", n);
    fflush(stdout);
    for (;;)
        sleep(60);
}

// Manual: NAME's addresses.
static int resolve(const char *name)
{
    struct addrinfo *res;
    int err = getaddrinfo(name, NULL, NULL, &res);
    if (err != 0) {
        printf("%s: %s\n", name, gai_strerror(err));
        return 1;
    }
    for (struct addrinfo *ai = res; ai != NULL; ai = ai->ai_next) {
        char host[INET6_ADDRSTRLEN];
        getnameinfo(ai->ai_addr, ai->ai_addrlen, host, sizeof host, NULL, 0, NI_NUMERICHOST);
        printf("%s\n", host);
    }
    freeaddrinfo(res);
    return 0;
}

// Manual: GET PATH from HOST:PORT; prints up to 10 lines of the reply.
static int get(const char *host, const char *port, const char *path)
{
    struct addrinfo hints = { .ai_socktype = SOCK_STREAM }, *res;
    int err = getaddrinfo(host, port, &hints, &res);
    if (err != 0) {
        printf("%s: %s\n", host, gai_strerror(err));
        return 1;
    }
    int s = socket(res->ai_family, res->ai_socktype, 0);
    if (s < 0 || connect(s, res->ai_addr, res->ai_addrlen) != 0) {
        printf("connect: %s\n", strerror(errno));
        freeaddrinfo(res);
        return 1;
    }
    freeaddrinfo(res);
    char req[256];
    int n = snprintf(req, sizeof req, "GET %s HTTP/1.0\r\nHost: %s\r\n\r\n", path, host);
    if (send(s, req, (size_t)n, 0) != n) {
        printf("send: %s\n", strerror(errno));
        return 1;
    }
    FILE *in = fdopen(s, "r");
    char line[256];
    for (int i = 0; i < 10 && fgets(line, sizeof line, in) != NULL; i++)
        fputs(line, stdout);
    fclose(in);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc > 1) {
        const char *mode = argv[1];
        if (strcmp(mode, "accept") == 0)
            return child_accept();
        if (strcmp(mode, "recv") == 0)
            return child_recv();
        if (strcmp(mode, "fill") == 0)
            return child_fill();
        if (strcmp(mode, "hold") == 0 && argc == 3)
            return hold(atoi(argv[2]));
        if (strcmp(mode, "resolve") == 0 && argc == 3)
            return resolve(argv[2]);
        if (strcmp(mode, "get") == 0 && (argc == 4 || argc == 5))
            return get(argv[2], argv[3], argc == 5 ? argv[4] : "/");
        fprintf(stderr, "usage: socktest [accept | recv | fill | hold N | resolve NAME | "
                        "get HOST PORT [PATH]]\n");
        return 2;
    }
    test_tcp();
    test_big_transfer();
    test_refused_and_nonblocking_connect();
    test_udp(AF_INET);
    test_udp(AF_INET6);
    test_tcp6();
    test_raw_icmp();
    test_nonblocking();
    test_poll();
    test_kills();
    test_spawn_stdio();
    test_limit();
    test_resolver();
    test_addresses();
    test_bad_use();
    test_fcntl_dup();
    printf("socktest: %d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
