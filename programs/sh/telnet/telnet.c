// telnet: an interactive Telnet (RFC 854) client (task 8.9).
// Usage: telnet host [port]. Ctrl-] ends the session at once. The protocol is
// in telnet_proto.c; this file does the I/O: lookup, connect, the terminal's
// modes and the poll loop. The client is passive: it only answers the
// server's option requests. The terminal is cooked (our TTY edits and echoes
// the line) until the server says it will echo, then raw.
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <termios.h>
#include <unistd.h>

#include "telnet_proto.h"

#define USAGE "usage: telnet host [port]\n"

static int is_tty;                 // stdin is a terminal: modes are switched
static struct termios cooked_mode; // saved at start
static int raw_now;                // the terminal is in raw mode

static int parse_port(const char *s)
{
    char *end;
    long v = strtol(s, &end, 10);
    return (*s >= '0' && *s <= '9' && *end == '\0' && v >= 1 && v <= 65535) ? (int)v : -1;
}

static void set_blocking(int fd, int blocking)
{
    int fl = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, blocking ? (fl & ~O_NONBLOCK) : (fl | O_NONBLOCK));
}

// Write all of buf to fd; 0 or -1 (errno set).
static int write_all(int fd, const uint8_t *buf, size_t n, int is_socket)
{
    while (n > 0) {
        ssize_t w = is_socket ? send(fd, buf, n, 0) : write(fd, buf, n);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        buf += w;
        n -= (size_t)w;
    }
    return 0;
}

// --- the terminal

static void set_raw(int raw)
{
    if (!is_tty || raw == raw_now)
        return;
    struct termios t = cooked_mode;
    if (raw) {
        t.c_lflag &= ~(tcflag_t)(ICANON | ECHO | ISIG);
        t.c_iflag &= ~(tcflag_t)ICRNL;
        t.c_cc[VMIN] = 1;
        t.c_cc[VTIME] = 0;
    }
    tcsetattr(0, TCSANOW, &t);
    raw_now = raw;
}

static void terminal_size(int *rows, int *cols)
{
    struct winsize ws;
    if (is_tty && ioctl(0, TIOCGWINSZ, &ws) == 0 && ws.ws_row > 0 && ws.ws_col > 0) {
        *rows = ws.ws_row;
        *cols = ws.ws_col;
    } else {
        *rows = 24;
        *cols = 80;
    }
}

// --- connecting

static const char *addr_text(const struct sockaddr *sa, char *buf, size_t size)
{
    const void *a = sa->sa_family == AF_INET6 ? (const void *)&((const struct sockaddr_in6 *)sa)->sin6_addr
                                              : (const void *)&((const struct sockaddr_in *)sa)->sin_addr;
    if (inet_ntop(sa->sa_family, a, buf, (socklen_t)size) == NULL)
        snprintf(buf, size, "?");
    return buf;
}

// A socket connected to ai, or -1 with errno set.
static int connect_to(const struct addrinfo *ai)
{
    int fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
    if (fd < 0)
        return -1;
    set_blocking(fd, 0);
    int err = 0;
    if (connect(fd, ai->ai_addr, ai->ai_addrlen) != 0) {
        err = errno;
        if (err == EINPROGRESS) {
            struct pollfd p = { .fd = fd, .events = POLLOUT };
            if (poll(&p, 1, -1) < 0) {
                err = errno;
            } else {
                socklen_t len = sizeof err;
                if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) != 0)
                    err = errno;
                else if (err == ECONNRESET)
                    err = ECONNREFUSED;   // lwIP: a reset answering the SYN; Unix: refused
            }
        }
    }
    if (err != 0) {
        close(fd);
        errno = err;
        return -1;
    }
    set_blocking(fd, 1);
    return fd;
}

// The connected socket, or -1 after printing why.
static int dial(const char *host, int port)
{
    char service[8];
    snprintf(service, sizeof service, "%d", port);
    struct addrinfo hints, *list;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_NUMERICSERV;
    int g = getaddrinfo(host, service, &hints, &list);
    if (g != 0) {
        fprintf(stderr, "telnet: %s: %s\n", host, gai_strerror(g));
        return -1;
    }
    int fd = -1;
    for (const struct addrinfo *ai = list; ai != NULL && fd < 0; ai = ai->ai_next) {
        char text[INET6_ADDRSTRLEN];
        addr_text(ai->ai_addr, text, sizeof text);
        printf("Trying %s...\n", text);
        fflush(stdout);
        fd = connect_to(ai);
        if (fd < 0)
            fprintf(stderr, "telnet: connect to address %s: %s\n", text, strerror(errno));
    }
    freeaddrinfo(list);
    return fd;
}

// --- the session

// Ends the session: terminal back to normal, then the message.
static int finish(const char *message, int status)
{
    set_raw(0);
    if (message != NULL) {
        fputs(message, status == 0 ? stdout : stderr);
        fflush(stdout);
    }
    return status;
}

// Runs until the server closes or the user quits. Exit status.
static int session(int fd)
{
    int rows, cols;
    terminal_size(&rows, &cols);
    telnet_t t;
    telnet_init(&t, rows, cols);

    struct pollfd p[2] = { { .fd = fd, .events = POLLIN }, { .fd = 0, .events = POLLIN } };
    int stdin_open = 1;
    uint8_t in[TELNET_CHUNK], data[TELNET_CHUNK], reply[TELNET_REPLY_MAX], out[2 * TELNET_CHUNK];
    for (;;) {
        int r = poll(p, stdin_open ? 2 : 1, 1000);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            fprintf(stderr, "telnet: poll: %s\n", strerror(errno));
            return finish(NULL, 1);
        }
        // The size is rechecked at least once a second: no SIGWINCH here.
        terminal_size(&rows, &cols);
        size_t n = telnet_resize(&t, rows, cols, reply);
        if (n > 0 && write_all(fd, reply, n, 1) != 0)
            goto send_failed;
        if (r == 0)
            continue;

        if (p[0].revents & (POLLIN | POLLHUP | POLLERR)) {
            ssize_t got = recv(fd, in, sizeof in, 0);
            if (got < 0) {
                char msg[96];
                snprintf(msg, sizeof msg, "telnet: %s\n", strerror(errno));
                return finish(msg, 1);
            }
            if (got == 0)
                return finish("Connection closed by foreign host.\n", 0);
            size_t dlen, rlen;
            telnet_from_net(&t, in, (size_t)got, data, &dlen, reply, &rlen);
            set_raw(telnet_raw(&t));
            if (write_all(1, data, dlen, 0) != 0 || (rlen > 0 && write_all(fd, reply, rlen, 1) != 0))
                goto send_failed;
        }
        if (stdin_open && (p[1].revents & (POLLIN | POLLHUP))) {
            ssize_t got = read(0, in, sizeof in);
            if (got < 0) {
                fprintf(stderr, "telnet: read: %s\n", strerror(errno));
                return finish(NULL, 1);
            }
            if (got == 0) {
                if (!is_tty)
                    stdin_open = 0;   // a file or pipe ended; a terminal's Ctrl-D is ignored
                continue;
            }
            int quit;
            n = telnet_from_user(in, (size_t)got, raw_now, out, &quit);
            if (write_all(fd, out, n, 1) != 0)
                goto send_failed;
            if (quit)
                return finish("Connection closed.\n", 0);
        }
    }
send_failed:;
    char msg[96];
    snprintf(msg, sizeof msg, "telnet: %s\n", strerror(errno));
    return finish(msg, 1);
}

int main(int argc, char **argv)
{
    int port = 23;
    if (argc < 2 || argc > 3 || argv[1][0] == '-' || (argc == 3 && (port = parse_port(argv[2])) < 0)) {
        fputs(USAGE, stderr);
        return 2;
    }
    const char *host = argv[1];
    int fd = dial(host, port);
    if (fd < 0)
        return 1;
    printf("Connected to %s.\nEscape character is '^]'.\n", host);
    fflush(stdout);

    is_tty = tcgetattr(0, &cooked_mode) == 0;
    int status = session(fd);
    close(fd);
    return status;
}
