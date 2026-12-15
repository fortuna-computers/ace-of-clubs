// ping: ICMP echo requests, once a second, with the round-trip time of each
// reply (task 8.14). Ctrl-C stops it and prints the statistics.
//
//   ping [-c COUNT] [-s SIZE] HOST
//
// There are no signals here, so with a terminal on stdin ping turns ISIG,
// ICANON and ECHO off and reads the Ctrl-C byte itself; the terminal is put
// back on every way out. lwIP fills in the ICMPv6 checksum itself. Not a terminal: Ctrl-C ends it the usual way.
// Exit status: 0 if any reply came, 1 if none, 2 on errors.
// The logic without I/O is in ping_icmp.c.
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include <arpa/inet.h>

#include "ping_icmp.h"

#define INTERVAL_US     1000000
#define LINGER_US       2000000   // after the last request of -c, wait this long
#define CTRL_C          0x03

static int usage(void)
{
    fprintf(stderr, "usage: ping [-c count] [-s size] host\n");
    return 2;
}

static int64_t now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}

// A number in min..max, or -1.
static long number(const char *text, long min, long max)
{
    char *end;
    errno = 0;
    long n = strtol(text, &end, 10);
    return end != text && *end == '\0' && errno == 0 && n >= min && n <= max ? n : -1;
}

// --- the terminal

static struct termios saved_termios;
static int terminal_changed;

static void terminal_raw(void)
{
    if (!isatty(0) || tcgetattr(0, &saved_termios) != 0)
        return;
    struct termios raw = saved_termios;
    raw.c_lflag &= ~(tcflag_t)(ISIG | ICANON | ECHO);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    terminal_changed = tcsetattr(0, TCSANOW, &raw) == 0;
}

static void terminal_restore(void)
{
    if (terminal_changed)
        tcsetattr(0, TCSANOW, &saved_termios);
    terminal_changed = 0;
}

// --- the run

typedef struct {
    int64_t sent_at;
    int answered;
    uint16_t seq;   // 0: slot never used
} slot_t;

static const char *address_text(const struct sockaddr *sa, char *buf, size_t size)
{
    const void *a = sa->sa_family == AF_INET6 ? (const void *)&((const struct sockaddr_in6 *)sa)->sin6_addr
                                              : (const void *)&((const struct sockaddr_in *)sa)->sin_addr;
    return inet_ntop(sa->sa_family, a, buf, (socklen_t)size);
}

// A reply read from the socket: print it and count it.
static void handle_reply(const uint8_t *pkt, size_t len, int v6, uint16_t id, const char *from,
                         slot_t *slots, ping_stats_t *stats)
{
    ping_reply_t r;
    if (!ping_parse(pkt, len, v6, id, &r))
        return;
    slot_t *slot = &slots[r.seq % PING_TABLE];
    if (slot->seq != r.seq)
        return;   // too old, or never sent
    int64_t rtt = now_us() - slot->sent_at;
    char ms[24], ttl[16] = "";
    if (r.ttl >= 0)
        snprintf(ttl, sizeof ttl, " ttl=%d", r.ttl);
    printf("%u bytes from %s: icmp_seq=%u%s time=%s ms%s%s\n", (unsigned)r.icmp_len, from, r.seq, ttl,
           ping_ms_text(rtt, ms, sizeof ms), r.payload_ok ? "" : " (corrupted)",
           slot->answered ? " (DUP!)" : "");
    if (!slot->answered)
        ping_stats_reply(stats, rtt);
    slot->answered = 1;
}

// Send requests and print replies until Ctrl-C or count requests have been
// answered or waited for. Returns the exit status.
static int run(int sock, const struct addrinfo *ai, const char *host, const char *addr, int count, size_t size)
{
    int v6 = ai->ai_family == AF_INET6;
    uint16_t id = (uint16_t)(getpid() & 0xffff);
    static uint8_t request[PING_ICMP_HEADER + PING_DATA_MAX];
    static uint8_t reply[2048];
    slot_t slots[PING_TABLE];
    ping_stats_t stats;
    memset(slots, 0, sizeof slots);
    memset(&stats, 0, sizeof stats);

    printf("PING %s (%s): %u data bytes\n", host, addr, (unsigned)size);
    fflush(stdout);
    terminal_raw();

    struct pollfd fds[2] = { { .fd = sock, .events = POLLIN }, { .fd = 0, .events = POLLIN } };
    int watch_stdin = terminal_changed;   // only when ping owns the terminal
    int64_t next_send = now_us();
    int64_t deadline = 0;   // set after the last request of -c
    uint16_t seq = 0;
    int stop = 0;

    while (!stop) {
        int64_t now = now_us();
        if (deadline == 0 && now >= next_send) {
            seq++;
            size_t n = ping_build_request(request, v6, id, seq, size);
            slot_t *slot = &slots[seq % PING_TABLE];
            slot->seq = seq;
            slot->answered = 0;
            slot->sent_at = now_us();
            stats.sent++;
            if (sendto(sock, request, n, 0, ai->ai_addr, ai->ai_addrlen) < 0)
                fprintf(stderr, "ping: sendto: %s\n", strerror(errno));
            next_send += INTERVAL_US;
            if (count > 0 && stats.sent >= (unsigned)count)   // seq wraps at 65535
                deadline = now_us() + LINGER_US;
        }
        if (count > 0 && stats.received >= (unsigned)count)
            break;
        now = now_us();
        if (deadline != 0 && now >= deadline)
            break;
        int64_t wake = deadline != 0 ? deadline : next_send;
        int64_t wait_us = wake - now;
        int timeout_ms = wait_us <= 0 ? 0 : (int)((wait_us + 999) / 1000);
        int r = poll(fds, watch_stdin ? 2 : 1, timeout_ms);
        if (r < 0) {
            if (errno != EINTR)
                fprintf(stderr, "ping: poll: %s\n", strerror(errno));
            break;
        }
        if (fds[0].revents & POLLIN) {
            struct sockaddr_storage from;
            socklen_t from_len = sizeof from;
            ssize_t n = recvfrom(sock, reply, sizeof reply, 0, (struct sockaddr *)&from, &from_len);
            if (n >= 0) {
                char from_text[INET6_ADDRSTRLEN] = "?";
                address_text((struct sockaddr *)&from, from_text, sizeof from_text);
                handle_reply(reply, (size_t)n, v6, id, from_text, slots, &stats);
            }
        }
        if (watch_stdin && (fds[1].revents & POLLIN)) {
            char c[16];
            ssize_t n = read(0, c, sizeof c);
            if (n <= 0)
                watch_stdin = 0;
            for (ssize_t i = 0; i < n; i++)
                if (c[i] == CTRL_C)
                    stop = 1;
        }
    }
    terminal_restore();

    char text[200];
    printf("--- %s ping statistics ---\n%s\n", host, ping_stats_text(&stats, text, sizeof text));
    return stats.received > 0 ? 0 : 1;
}

int main(int argc, char **argv)
{
    long count = 0, size = 56;
    int i = 1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1] != '\0'; i++) {
        if (strcmp(argv[i], "-c") == 0 && i + 1 < argc) {
            count = number(argv[++i], 1, 1000000);
            if (count < 0)
                return usage();
        } else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
            size = number(argv[++i], 0, PING_DATA_MAX);
            if (size < 0)
                return usage();
        } else {
            return usage();
        }
    }
    if (argc - i != 1)
        return usage();
    const char *host = argv[i];

    struct addrinfo hints, *ai;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_RAW;
    int g = getaddrinfo(host, NULL, &hints, &ai);
    if (g != 0) {
        fprintf(stderr, "ping: %s: %s\n", host, gai_strerror(g));
        return 2;
    }
    int v6 = ai->ai_family == AF_INET6;
    int sock = socket(ai->ai_family, SOCK_RAW, v6 ? IPPROTO_ICMPV6 : IPPROTO_ICMP);
    if (sock < 0) {
        fprintf(stderr, "ping: socket: %s\n", strerror(errno));
        freeaddrinfo(ai);
        return 2;
    }
    char addr[INET6_ADDRSTRLEN] = "?";
    address_text(ai->ai_addr, addr, sizeof addr);
    int status = run(sock, ai, host, addr, (int)count, (size_t)size);
    close(sock);
    freeaddrinfo(ai);
    return status;
}
