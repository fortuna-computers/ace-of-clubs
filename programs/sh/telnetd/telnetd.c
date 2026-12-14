// telnetd: a Telnet server (task 8.6a). One process, one poll() loop over the
// listening socket and every session (a socket, a pty master and the sh on the
// pty's slave). Clear text: LAN only by default, password from [telnetd].
//
//   telnetd [-p PORT]
//
// Settings: telnetd.port (23), telnetd.password (required), telnetd.allow
// (lan, the default, or any). Runs in the foreground until killed.
#include <arpa/inet.h>
#include <ace/config.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <pty.h>
#include <spawn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "telnetd_addr.h"
#include "telnetd_auth.h"
#include "telnetd_proto.h"

#define TELNETD_MAX_SESSIONS 4
#define SHELL_PATH           "/sys/sh/sh"
#define DEFAULT_TERM         "xterm-16color"
#define TO_NET_SIZE          2048   // bytes waiting for the socket
#define TO_PTY_SIZE          1024   // bytes waiting for the pty
#define PTY_WRITE_MAX        64     // per write: a pty write waits for room
#define CLOSE_GRACE_MS       5000   // a closing session gets this long to flush
#define REAP_RETRY_MS        200

typedef struct {
    int active;
    int sock, master;       // master is -1 until the login succeeds
    pid_t pid;
    int logged_in, closing;
    uint32_t close_at;
    char peer[16];
    telnetd_proto_t proto;
    telnetd_login_t login;
    uint8_t to_net[TO_NET_SIZE];
    size_t to_net_len;
    uint8_t to_pty[TO_PTY_SIZE];
    size_t to_pty_len;
} session_t;

static session_t *sessions;   // TELNETD_MAX_SESSIONS entries
static pid_t pending_reap[16];   // shells that had not exited yet when their session closed
static const char *password;

static uint32_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u);
}

static void log_peer(const char *peer, const char *what)
{
    fprintf(stderr, "telnetd: %s: %s\n", peer, what);
}

// ---- Output queue ---------------------------------------------------------------

static void queue_net(session_t *s, const void *bytes, size_t n)
{
    if (n > sizeof s->to_net - s->to_net_len) {   // callers check room first: this is a bug
        fprintf(stderr, "telnetd: %s: output queue overflow, %zu bytes dropped\n", s->peer, n);
        return;
    }
    memcpy(s->to_net + s->to_net_len, bytes, n);
    s->to_net_len += n;
}

#define QUEUE_TEXT(s, lit) queue_net((s), (lit), sizeof(lit) - 1)

// ---- Sessions -------------------------------------------------------------------

static void reap_pending(void)
{
    for (size_t i = 0; i < sizeof pending_reap / sizeof pending_reap[0]; i++)
        if (pending_reap[i] > 0 && waitpid(pending_reap[i], NULL, WNOHANG) != 0)
            pending_reap[i] = 0;   // reaped (or gone: ECHILD)
}

static int any_pending(void)
{
    for (size_t i = 0; i < sizeof pending_reap / sizeof pending_reap[0]; i++)
        if (pending_reap[i] > 0)
            return 1;
    return 0;
}

static void session_close(session_t *s, const char *why)
{
    log_peer(s->peer, why);
    close(s->sock);
    if (s->master >= 0)
        close(s->master);   // sh gets the hang-up
    if (s->pid > 0 && waitpid(s->pid, NULL, WNOHANG) == 0) {
        size_t i;
        for (i = 0; i < sizeof pending_reap / sizeof pending_reap[0]; i++) {
            if (pending_reap[i] == 0) {
                pending_reap[i] = s->pid;
                break;
            }
        }
        if (i == sizeof pending_reap / sizeof pending_reap[0])
            fprintf(stderr, "telnetd: %s: shell %d is not reaped (table full)\n", s->peer, (int)s->pid);
    }
    memset(s, 0, sizeof *s);
}

// Send what is queued, then close: for the last words of a session.
static void session_finish(session_t *s, const char *why)
{
    s->closing = 1;
    s->close_at = now_ms() + CLOSE_GRACE_MS;
    if (s->master >= 0) {   // no more shell: its output no longer matters
        close(s->master);
        s->master = -1;
    }
    s->to_pty_len = 0;
    log_peer(s->peer, why);
}

// The shell, on a new pty, with TERM and the size the client reported.
static int start_shell(session_t *s)
{
    int slave;
    struct winsize ws = { .ws_row = (unsigned short)s->proto.rows, .ws_col = (unsigned short)s->proto.cols };
    if (openpty(&s->master, &slave, NULL, NULL, &ws) < 0) {
        fprintf(stderr, "telnetd: %s: openpty: %s\n", s->peer, strerror(errno));
        s->master = -1;
        return -1;
    }
    setenv("TERM", s->proto.has_term ? s->proto.term : DEFAULT_TERM, 1);
    posix_spawn_file_actions_t fa;
    posix_spawnattr_t at;
    posix_spawn_file_actions_init(&fa);
    posix_spawnattr_init(&at);
    for (int fd = 0; fd < 3; fd++)
        posix_spawn_file_actions_adddup2(&fa, slave, fd);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&at, 0);   // its own group: the pty's foreground job
    char *argv[] = { "sh", NULL };
    int err = posix_spawn(&s->pid, SHELL_PATH, &fa, &at, argv, environ);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&at);
    close(slave);
    if (err != 0) {
        fprintf(stderr, "telnetd: %s: can't run %s: %s\n", s->peer, SHELL_PATH, strerror(err));
        close(s->master);
        s->master = -1;
        s->pid = 0;
        return -1;
    }
    s->proto.size_changed = 0;
    return 0;
}

static void apply_size(session_t *s)
{
    if (!s->proto.size_changed || s->master < 0)
        return;
    s->proto.size_changed = 0;
    struct winsize ws = { .ws_row = (unsigned short)s->proto.rows, .ws_col = (unsigned short)s->proto.cols };
    if (ioctl(s->master, TIOCSWINSZ, &ws) < 0)
        fprintf(stderr, "telnetd: %s: TIOCSWINSZ %dx%d: %s\n", s->peer, s->proto.cols, s->proto.rows,
                strerror(errno));
}

static void login_result(session_t *s, telnetd_login_result_t r)
{
    switch (r) {
    case TELNETD_LOGIN_OK:
        if (start_shell(s) < 0) {
            QUEUE_TEXT(s, "\r\ncan't start the shell\r\n");
            session_finish(s, "no shell");
        } else {
            s->logged_in = 1;
            QUEUE_TEXT(s, "\r\n");
            log_peer(s->peer, "logged in");
        }
        break;
    case TELNETD_LOGIN_WRONG:
        QUEUE_TEXT(s, TELNETD_TXT_WRONG);
        log_peer(s->peer, "login failed");
        break;
    case TELNETD_LOGIN_FAILED:
        QUEUE_TEXT(s, TELNETD_TXT_WRONG);
        session_finish(s, "login failed, closing");
        break;
    case TELNETD_LOGIN_PROMPT:
        QUEUE_TEXT(s, TELNETD_TXT_PROMPT);
        break;
    case TELNETD_LOGIN_TIMED_OUT:
        QUEUE_TEXT(s, TELNETD_TXT_TIMEOUT);
        session_finish(s, "timed out");
        break;
    case TELNETD_LOGIN_MORE:
        break;
    }
}

// Socket -> proto -> login line or pty queue.
static void read_socket(session_t *s)
{
    uint8_t in[TELNETD_CHUNK], data[TELNETD_CHUNK], reply[TELNETD_REPLY_MAX];
    size_t room = sizeof s->to_pty - s->to_pty_len;
    size_t want = room < sizeof in ? room : sizeof in;
    if (!s->logged_in)
        want = sizeof in;
    ssize_t n = recv(s->sock, in, want, 0);
    if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) {
        session_close(s, n == 0 ? "closed" : "closed (socket error)");
        return;
    }
    if (n < 0)
        return;
    size_t dlen, rlen;
    telnetd_from_net(&s->proto, in, (size_t)n, data, &dlen, reply, &rlen);
    queue_net(s, reply, rlen);
    if (s->logged_in) {
        memcpy(s->to_pty + s->to_pty_len, data, dlen);
        s->to_pty_len += dlen;
        apply_size(s);
    } else if (dlen > 0 && !s->closing) {
        login_result(s, telnetd_login_feed(&s->login, data, dlen, now_ms(), password));
    }
}

// Master -> to_net. EIO (or EOF): the shell has gone.
static void read_master(session_t *s)
{
    uint8_t buf[TELNETD_CHUNK], out[2 * TELNETD_CHUNK];
    ssize_t n = read(s->master, buf, sizeof buf);
    if (n > 0) {
        queue_net(s, out, telnetd_to_net(buf, (size_t)n, out));
    } else if (n == 0 || (errno != EAGAIN && errno != EINTR)) {
        session_finish(s, "shell ended");
    }
}

static void write_master(session_t *s)
{
    size_t n = s->to_pty_len < PTY_WRITE_MAX ? s->to_pty_len : PTY_WRITE_MAX;
    ssize_t w = write(s->master, s->to_pty, n);
    if (w > 0) {
        memmove(s->to_pty, s->to_pty + w, s->to_pty_len - (size_t)w);
        s->to_pty_len -= (size_t)w;
    } else if (w < 0 && errno != EAGAIN && errno != EINTR) {
        session_finish(s, "shell ended");
    }
}

// Returns 0 when the session was closed.
static int write_socket(session_t *s)
{
    ssize_t w = send(s->sock, s->to_net, s->to_net_len, 0);
    if (w > 0) {
        memmove(s->to_net, s->to_net + w, s->to_net_len - (size_t)w);
        s->to_net_len -= (size_t)w;
    } else if (w < 0 && errno != EAGAIN && errno != EINTR) {
        session_close(s, "closed (socket error)");
        return 0;
    }
    return 1;
}

// ---- Accepting ------------------------------------------------------------------

static void set_nonblocking(int fd)
{
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
}

static void accept_one(int listener, int allow_any)
{
    struct sockaddr_in peer;
    socklen_t len = sizeof peer;
    int fd = accept(listener, (struct sockaddr *)&peer, &len);
    if (fd < 0) {
        if (errno != EAGAIN && errno != EINTR)
            fprintf(stderr, "telnetd: accept: %s\n", strerror(errno));
        return;
    }
    char ip[16] = "?";
    inet_ntop(AF_INET, &peer.sin_addr, ip, sizeof ip);
    if (!telnetd_allowed(ntohl(peer.sin_addr.s_addr), allow_any)) {
        log_peer(ip, "rejected");
        close(fd);
        return;
    }
    set_nonblocking(fd);
    session_t *s = NULL;
    for (int i = 0; i < TELNETD_MAX_SESSIONS && s == NULL; i++)
        if (!sessions[i].active)
            s = &sessions[i];
    if (s == NULL) {
        log_peer(ip, "too many sessions");
        send(fd, "too many sessions\r\n", 19, 0);
        close(fd);
        return;
    }
    memset(s, 0, sizeof *s);
    s->active = 1;
    s->sock = fd;
    s->master = -1;
    strcpy(s->peer, ip);
    telnetd_proto_init(&s->proto);
    telnetd_login_init(&s->login, now_ms());
    uint8_t hello[TELNETD_HELLO_MAX];
    queue_net(s, hello, telnetd_proto_hello(&s->proto, hello));
    QUEUE_TEXT(s, TELNETD_TXT_BANNER);
    QUEUE_TEXT(s, TELNETD_TXT_PROMPT);
    log_peer(ip, "connected");
}

static int listen_on(int port)
{
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    sa.sin_len = sizeof sa;
    sa.sin_family = AF_INET;
    sa.sin_port = htons((uint16_t)port);
    sa.sin_addr.s_addr = htonl(INADDR_ANY);
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    int one = 1;
    if (fd >= 0)
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (fd < 0 || bind(fd, (struct sockaddr *)&sa, sizeof sa) != 0 || listen(fd, 4) != 0) {
        fprintf(stderr, "telnetd: bind to port %d failed: %s\n", port, strerror(errno));
        if (fd >= 0)
            close(fd);
        return -1;
    }
    set_nonblocking(fd);
    return fd;
}

// ---- The loop ---------------------------------------------------------------------

static int session_poll_timeout(const session_t *s, uint32_t now)
{
    uint32_t wait = UINT32_MAX;
    if (s->closing) {
        wait = s->to_net_len == 0 ? 0 : s->close_at - now;
        if ((int32_t)wait < 0)
            wait = 0;
    } else if (!s->logged_in) {
        wait = telnetd_login_wait_ms(&s->login, now);
    }
    return wait > (uint32_t)INT32_MAX ? -1 : (int)wait;
}

static void run(int listener, int allow_any)
{
    for (;;) {
        struct pollfd pf[1 + 2 * TELNETD_MAX_SESSIONS];
        session_t *owner[1 + 2 * TELNETD_MAX_SESSIONS];
        int is_master[1 + 2 * TELNETD_MAX_SESSIONS];
        int np = 0, timeout = -1;
        uint32_t now = now_ms();

        reap_pending();
        for (int i = 0; i < TELNETD_MAX_SESSIONS; i++) {
            session_t *s = &sessions[i];
            if (!s->active)
                continue;
            if (!s->logged_in && !s->closing)
                login_result(s, telnetd_login_timer(&s->login, now));
            if (s->closing && (s->to_net_len == 0 || (int32_t)(now - s->close_at) >= 0)) {
                session_close(s, "closed");
                continue;
            }
            int t = session_poll_timeout(s, now);
            if (t >= 0 && (timeout < 0 || t < timeout))
                timeout = t;
            size_t net_room = sizeof s->to_net - s->to_net_len;
            short ev = s->to_net_len > 0 ? POLLOUT : 0;
            if (!s->closing && net_room >= TELNETD_REPLY_MAX && (!s->logged_in || s->to_pty_len < sizeof s->to_pty))
                ev |= POLLIN;
            pf[np] = (struct pollfd){ .fd = s->sock, .events = ev };
            owner[np] = s;
            is_master[np++] = 0;
            if (s->master >= 0) {
                ev = s->to_pty_len > 0 ? POLLOUT : 0;
                if (net_room >= 2 * TELNETD_CHUNK)
                    ev |= POLLIN;
                pf[np] = (struct pollfd){ .fd = s->master, .events = ev };
                owner[np] = s;
                is_master[np++] = 1;
            }
        }
        if (any_pending() && (timeout < 0 || timeout > REAP_RETRY_MS))
            timeout = REAP_RETRY_MS;
        int nsessions = np;
        pf[np] = (struct pollfd){ .fd = listener, .events = POLLIN };
        np++;

        int r = poll(pf, (nfds_t)np, timeout);
        if (r < 0) {
            if (errno != EINTR)
                fprintf(stderr, "telnetd: poll: %s\n", strerror(errno));
            continue;
        }
        if (r == 0)
            continue;
        now = now_ms();
        // A session closed in this pass has its fds reused: skip its other entries.
        for (int i = 0; i < nsessions; i++) {
            session_t *s = owner[i];
            if (!s->active)
                continue;
            short got = pf[i].revents;
            if (is_master[i]) {
                if (s->master != pf[i].fd)
                    continue;
                if (got & POLLIN)
                    read_master(s);
                else if ((got & (POLLHUP | POLLERR)) && (pf[i].events & POLLIN))   // output first
                    session_finish(s, "shell ended");
                if (s->active && s->master >= 0 && (got & POLLOUT) && s->to_pty_len > 0)
                    write_master(s);
            } else {
                if (s->sock != pf[i].fd)
                    continue;
                if ((got & POLLOUT) && s->to_net_len > 0 && !write_socket(s))
                    continue;
                if (got & POLLIN)
                    read_socket(s);
                else if (got & (POLLHUP | POLLERR))
                    session_close(s, "closed");
            }
        }
        if (pf[nsessions].revents & POLLIN)
            accept_one(listener, allow_any);
    }
}

static int usage(void)
{
    fprintf(stderr, "usage: telnetd [-p PORT]\n");
    return 2;
}

int main(int argc, char **argv)
{
    int port = 23, port_set = 0;
    if (argc == 3 && strcmp(argv[1], "-p") == 0) {
        char *end;
        long v = strtol(argv[2], &end, 10);
        if (*argv[2] == '\0' || *end != '\0' || v < 1 || v > 65535)
            return usage();
        port = (int)v;
        port_set = 1;
    } else if (argc != 1) {
        return usage();
    }

    static char pw[TELNETD_PASSWORD_MAX + 1], buf[32];
    if (ace_config_get("telnetd", "password", "", pw, sizeof pw) != 0 || pw[0] == '\0') {
        fprintf(stderr, "telnetd: no password set (config set telnetd.password ...)\n");
        return 1;
    }
    password = pw;
    int allow_any = 0;
    ace_config_get("telnetd", "allow", "lan", buf, sizeof buf);
    if (strcmp(buf, "any") == 0) {
        allow_any = 1;
    } else if (strcmp(buf, "lan") != 0) {
        fprintf(stderr, "telnetd: telnetd.allow: '%s' is not lan or any\n", buf);
        return 1;
    }
    if (!port_set && ace_config_has("telnetd", "port")) {
        ace_config_get("telnetd", "port", "23", buf, sizeof buf);
        char *end;
        long v = strtol(buf, &end, 10);
        if (*buf == '\0' || *end != '\0' || v < 1 || v > 65535) {
            fprintf(stderr, "telnetd: telnetd.port: '%s' is not a port\n", buf);
            return 1;
        }
        port = (int)v;
    }

    sessions = calloc(TELNETD_MAX_SESSIONS, sizeof *sessions);
    if (sessions == NULL) {
        fprintf(stderr, "telnetd: out of memory\n");
        return 1;
    }
    memset(pending_reap, 0, sizeof pending_reap);

    const char *home = getenv("HOME");   // the shells start here
    if (home == NULL || chdir(home) != 0)
        chdir("/");

    int listener = listen_on(port);
    if (listener < 0)
        return 1;
    fprintf(stderr, "telnetd: listening on port %d\n", port);
    run(listener, allow_any);
    return 0;
}
