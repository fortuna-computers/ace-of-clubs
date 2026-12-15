// ssh: an SSH-2 client (task 8.12c). Usage: ssh [-p port] [-l user] [user@]host [command...]
// The protocol is the engine in ssh_proto.c (no I/O); this file does the I/O:
// lookup and connect, the host-key question and known_hosts, password prompts,
// the terminal (raw mode, window size, "~" escapes) and the exit status.
// Like telnet it passes bytes through: the terminal it runs in does the escape sequences.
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
#include <sys/stat.h>
#include <sys/time.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "ace/config.h"
#include "known_hosts.h"
#include "ssh_args.h"
#include "ssh_escape.h"
#include "ssh_proto.h"

#define EXIT_SSH_ERROR   255
#define KNOWN_HOSTS_MAX  65536
#define HANDSHAKE_MS     30000
#define SECRET_MAX       255

static int is_tty;                  // stdin is a terminal
static struct termios cooked_mode;  // saved at start
static int raw_now;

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

static void terminal_size(int *cols, int *rows)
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

static void wipe(void *p, size_t n)
{
    volatile unsigned char *v = p;
    while (n--)
        *v++ = 0;
}

// Reads one line of at most SECRET_MAX bytes from the terminal, byte by byte
// in raw mode. 0, or -1 when the user aborted (Ctrl-C, Ctrl-D, EOF); the
// terminal is back as it was either way.
static int read_line_raw(const char *prompt, int echo, char *buf)
{
    int was_raw = raw_now;
    set_raw(1);
    fputs(prompt, stderr);
    fflush(stderr);
    size_t n = 0;
    int rc = 0;
    for (;;) {
        unsigned char c;
        ssize_t r = read(0, &c, 1);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0 || c == 3 || c == 4) {
            rc = -1;
            break;
        }
        if (c == '\r' || c == '\n')
            break;
        if (c == 0x7f || c == 0x08) {
            if (n > 0) {
                n--;
                if (echo)
                    fputs("\b \b", stderr);
            }
        } else if (c == 0x15) {
            while (n > 0) {
                n--;
                if (echo)
                    fputs("\b \b", stderr);
            }
        } else if (c >= 0x20 && n < SECRET_MAX) {
            buf[n++] = (char)c;
            if (echo)
                fputc(c, stderr);
        }
        fflush(stderr);
    }
    buf[rc == 0 ? n : 0] = '\0';
    fputs("\r\n", stderr);
    fflush(stderr);
    if (!was_raw)
        set_raw(0);
    return rc;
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

// A nonblocking socket connected to ai, or -1 with errno set.
static int connect_to(const struct addrinfo *ai)
{
    int fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
    if (fd < 0)
        return -1;
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    int err = 0;
    if (connect(fd, ai->ai_addr, ai->ai_addrlen) != 0) {
        err = errno;
        if (err == EINPROGRESS) {
            struct pollfd p = { .fd = fd, .events = POLLOUT };
            if (poll(&p, 1, HANDSHAKE_MS) <= 0) {
                err = ETIMEDOUT;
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
    return fd;
}

// The connected socket (addr: its address as text), or -1 after printing why.
static int dial(const char *host, int port, char *addr, size_t addr_size)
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
        fprintf(stderr, "ssh: cannot resolve %s: %s\n", host, gai_strerror(g));
        return -1;
    }
    int fd = -1, err = 0;
    for (const struct addrinfo *ai = list; ai != NULL && fd < 0; ai = ai->ai_next) {
        fd = connect_to(ai);
        if (fd >= 0)
            addr_text(ai->ai_addr, addr, addr_size);
        else
            err = errno;
    }
    freeaddrinfo(list);
    if (fd < 0)
        fprintf(stderr, "ssh: connect to %s port %d: %s\n", host, port, strerror(err));
    return fd;
}

// --- known_hosts

static int known_hosts_path(char *path, size_t size, const char *file)
{
    const char *home = getenv("HOME");
    if (home == NULL || home[0] == '\0')
        return -1;
    return snprintf(path, size, "%s/.ssh%s%s", home, file[0] ? "/" : "", file) < (int)size ? 0 : -1;
}

// The file as a NUL-terminated string (malloc), or NULL when it is missing,
// unreadable or over 64 KB (then *why says so; ENOENT is not worth a word).
static char *read_known_hosts(const char *path, const char **why)
{
    *why = NULL;
    FILE *f = fopen(path, "r");
    if (f == NULL) {
        if (errno != ENOENT)
            *why = strerror(errno);
        return NULL;
    }
    char *text = malloc(KNOWN_HOSTS_MAX + 1);
    if (text != NULL) {
        size_t n = fread(text, 1, KNOWN_HOSTS_MAX + 1, f);
        if (n > KNOWN_HOSTS_MAX) {
            *why = "known_hosts too big";
            free(text);
            text = NULL;
        } else {
            text[n] = '\0';
        }
    }
    fclose(f);
    return text;
}

// Appends the line for a new host key; NULL on success, else why not.
static const char *save_host_key(const char *name, const uint8_t *key, size_t key_len)
{
    char dir[300], path[320], line[KH_NAME_MAX + 160];
    if (known_hosts_path(dir, sizeof dir, "") != 0 || known_hosts_path(path, sizeof path, "known_hosts") != 0)
        return "no HOME";
    if (mkdir(dir, 0700) != 0 && errno != EEXIST)
        return strerror(errno);
    size_t n = kh_line(name, key, key_len, line, sizeof line);
    if (n == 0)
        return "host name too long";
    FILE *f = fopen(path, "a");
    if (f == NULL)
        return strerror(errno);
    const char *why = NULL;
    if (fwrite(line, 1, n, f) != n)
        why = strerror(errno);
    if (fclose(f) != 0 && why == NULL)
        why = strerror(errno);
    return why;
}

// Decides whether to trust the server's key: 0 yes, -1 no (the reason is printed).
static int check_host_key(const ssh_event_t *ev, const ssh_args_t *a, const char *addr)
{
    char name[KH_NAME_MAX], path[320];
    kh_host_name(a->host, a->port, name);
    const char *why = NULL;
    char *text = NULL;
    if (known_hosts_path(path, sizeof path, "known_hosts") == 0) {
        text = read_known_hosts(path, &why);
        if (why != NULL)
            fprintf(stderr, "ssh: cannot read %s: %s\n", path, why);
    }
    kh_result_t r = kh_check(text ? text : "", name, ev->key_type, ev->key, ev->key_len);
    free(text);
    if (r == KH_OK)
        return 0;
    if (r == KH_CHANGED) {
        fprintf(stderr,
                "@@@ WARNING: THE HOST KEY FOR %s HAS CHANGED @@@\n"
                "Someone could be eavesdropping on you (man-in-the-middle), or the\n"
                "server's key was replaced. New key fingerprint: %s\n"
                "If you trust the change, remove the old line for %s from\n"
                "%s.\n"
                "Host key verification failed.\n",
                name, ev->fingerprint, name, path[0] ? path : "$HOME/.ssh/known_hosts");
        return -1;
    }
    if (!is_tty) {
        fprintf(stderr, "ssh: host key for %s is not known and there is no terminal to ask\n", name);
        return -1;
    }
    if (r == KH_OTHER_TYPES)
        fprintf(stderr, "ssh: known_hosts has only keys of other types for %s\n", name);
    fprintf(stderr,
            "The authenticity of host '%s (%s)' can't be established.\n"
            "ED25519 key fingerprint is %s.\n"
            "Are you sure you want to continue connecting (yes/no)? ",
            name, addr, ev->fingerprint);
    for (;;) {
        char answer[16];
        if (fgets(answer, sizeof answer, stdin) == NULL) {
            fputs("\nHost key verification failed.\n", stderr);
            return -1;
        }
        answer[strcspn(answer, "\r\n")] = '\0';
        if (strcmp(answer, "yes") == 0)
            break;
        if (strcmp(answer, "no") == 0) {
            fputs("Host key verification failed.\n", stderr);
            return -1;
        }
        fputs("Please type 'yes' or 'no': ", stderr);
    }
    const char *bad = save_host_key(name, ev->key, ev->key_len);
    if (bad != NULL)
        fprintf(stderr, "ssh: not saved: %s\n", bad);
    else
        fprintf(stderr, "Warning: Permanently added '%s' (ED25519) to the list of known hosts.\n", name);
    return 0;
}

// --- the session

typedef struct {
    ssh_t *s;
    int fd;
    const ssh_args_t *args;
    char addr[INET6_ADDRSTRLEN];
    int pty;
    int ready;
    int key_seen;            // the key exchange is over (the host key event came)
    int stdin_open;          // still reading stdin
    int eof_sent;
    int have_status;         // the remote command's status arrived
    int status;
    int out_blocked;         // the socket's send buffer is full
    ssh_esc_t esc;
    uint8_t pend[2048];      // typed bytes the server's window has not taken yet
    size_t pend_n, pend_off;
    int cols, rows;
    int result;              // -2: running; else the exit status
} session_t;

static void say_closed(const session_t *x)
{
    if (x->pty) {
        set_raw(0);
        fprintf(stderr, "Connection to %s closed.\n", x->args->host);
    }
}

// Sends what the engine has waiting; stops when the socket is full.
static int flush_out(session_t *x)
{
    const uint8_t *p;
    size_t n;
    x->out_blocked = 0;
    while ((n = ssh_output(x->s, &p)) > 0) {
        ssize_t w = send(x->fd, p, n, 0);
        if (w < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                x->out_blocked = 1;
                return 0;
            }
            if (errno == EINTR)
                continue;
            return -1;
        }
        ssh_output_done(x->s, (size_t)w);
    }
    return 0;
}

static int write_all(int fd, const uint8_t *p, size_t n)
{
    while (n > 0) {
        ssize_t w = write(fd, p, n);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        p += w;
        n -= (size_t)w;
    }
    return 0;
}

// Answers the login prompts of one event: 0, or -1 (aborted; message printed).
static int answer_prompts(session_t *x, const ssh_event_t *ev)
{
    if (!is_tty) {
        fputs("ssh: no terminal to ask for a password\n", stderr);
        return -1;
    }
    if (ev->name != NULL && ev->name[0])
        fprintf(stderr, "%s\n", ev->name);
    if (ev->instruction != NULL && ev->instruction[0])
        fprintf(stderr, "%s\n", ev->instruction);
    char bufs[SSH_MAX_PROMPTS][SECRET_MAX + 1];
    const char *answers[SSH_MAX_PROMPTS];
    int rc = 0, n = ev->n_prompts;
    for (int i = 0; i < n; i++) {
        answers[i] = bufs[i];
        if (read_line_raw(ev->prompts[i], ev->echo[i], bufs[i]) != 0) {
            rc = -1;
            break;
        }
    }
    if (rc == 0 && ssh_auth_answer(x->s, answers, n) != 0)
        rc = 1;   // the engine failed: its error is reported by the caller
    wipe(bufs, sizeof bufs);
    return rc;
}

// Handles every event waiting. Sets x->result when the session is over.
static void handle_events(session_t *x)
{
    ssh_event_t ev;
    while (x->result == -2 && ssh_next_event(x->s, &ev)) {
        switch (ev.type) {
        case SSH_EV_HOSTKEY:
            x->key_seen = 1;
            if (check_host_key(&ev, x->args, x->addr) != 0)
                x->result = EXIT_SSH_ERROR;
            else if (ssh_hostkey_ok(x->s) != 0) {
                fprintf(stderr, "ssh: %s\n", ssh_error(x->s));
                x->result = EXIT_SSH_ERROR;
            }
            break;
        case SSH_EV_BANNER:
            fputs(ev.text, stderr);
            break;
        case SSH_EV_PROMPT: {
            int r = answer_prompts(x, &ev);
            if (r != 0) {
                if (r > 0)
                    fprintf(stderr, "ssh: %s\n", ssh_error(x->s));
                x->result = EXIT_SSH_ERROR;
            }
            break;
        }
        case SSH_EV_AUTH_FAILED:
            fputs("Permission denied, please try again.\n", stderr);
            break;
        case SSH_EV_READY:
            x->ready = 1;
            if (x->pty)
                set_raw(1);
            break;
        case SSH_EV_DATA:
            if (write_all(ev.stream == 1 ? 2 : 1, ev.data, ev.len) != 0)
                x->result = EXIT_SSH_ERROR;
            break;
        case SSH_EV_EXIT:
            x->have_status = 1;
            x->status = ev.status;
            if (ev.signal != NULL) {
                set_raw(0);
                fprintf(stderr, "ssh: remote command killed by signal %s\n", ev.signal);
            }
            break;
        case SSH_EV_CLOSED:
            say_closed(x);
            x->result = x->have_status ? x->status : EXIT_SSH_ERROR;
            break;
        }
    }
}

// Gives the engine the typed bytes it has not taken, then EOF when stdin ended.
static void push_stdin(session_t *x)
{
    if (!x->ready)
        return;
    if (x->pend_off < x->pend_n)
        x->pend_off += ssh_send(x->s, x->pend + x->pend_off, x->pend_n - x->pend_off);
    if (x->pend_off == x->pend_n)
        x->pend_off = x->pend_n = 0;
    if (!x->stdin_open && x->pend_n == 0 && !x->eof_sent) {
        ssh_send_eof(x->s);
        x->eof_sent = 1;
    }
}

static void print_escape_help(void)
{
    fputs("Supported escape sequences:\r\n"
          " ~.  - terminate connection\r\n"
          " ~?  - this message\r\n"
          " ~~  - send the escape character by typing it twice\r\n"
          "(Note that escapes are only recognized immediately after newline.)\r\n", stderr);
}

static void read_stdin(session_t *x)
{
    uint8_t in[512];
    ssize_t got = read(0, in, sizeof in);
    if (got < 0) {
        if (errno != EINTR && errno != EAGAIN)
            x->stdin_open = 0;
        return;
    }
    if (got == 0) {
        x->stdin_open = 0;
        return;
    }
    if (!x->pty) {
        memcpy(x->pend, in, (size_t)got);
        x->pend_n = (size_t)got;
        return;
    }
    uint8_t out[sizeof in + 1];
    int action;
    size_t n = ssh_esc_filter(&x->esc, in, (size_t)got, out, &action);
    memcpy(x->pend, out, n);
    x->pend_n = n;
    if (action & SSH_ESC_HELP)
        print_escape_help();
    if (action & SSH_ESC_DISCONNECT) {
        ssh_disconnect(x->s, "closed by the user");
        flush_out(x);
        say_closed(x);
        x->result = EXIT_SSH_ERROR;
    }
}

static long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

// Runs until the session ends. The exit status.
static int session(session_t *x)
{
    uint8_t in[2048];
    long deadline = now_ms() + HANDSHAKE_MS;
    x->result = -2;
    while (x->result == -2) {
        if (flush_out(x) != 0) {
            fprintf(stderr, "ssh: %s\n", strerror(errno));
            return EXIT_SSH_ERROR;
        }
        struct pollfd p[2] = {
            { .fd = x->fd, .events = (short)(POLLIN | (x->out_blocked ? POLLOUT : 0)) },
            { .fd = 0, .events = POLLIN },
        };
        int want_stdin = x->ready && x->stdin_open && x->pend_n == 0;
        int timeout = 1000;
        if (!x->key_seen) {   // the 30 s cover the key exchange only
            long left = deadline - now_ms();
            if (left <= 0) {
                set_raw(0);
                fprintf(stderr, "ssh: timed out waiting for %s\n", x->args->host);
                return EXIT_SSH_ERROR;
            }
            if (left < timeout)
                timeout = (int)left;
        }
        int r = poll(p, want_stdin ? 2 : 1, timeout);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            fprintf(stderr, "ssh: poll: %s\n", strerror(errno));
            return EXIT_SSH_ERROR;
        }
        if (x->pty && x->ready) {   // no SIGWINCH: look every wake-up
            int cols, rows;
            terminal_size(&cols, &rows);
            if (cols != x->cols || rows != x->rows) {
                x->cols = cols;
                x->rows = rows;
                ssh_window_change(x->s, cols, rows);
            }
        }
        if (r > 0 && (p[0].revents & (POLLIN | POLLHUP | POLLERR))) {
            ssize_t got = recv(x->fd, in, sizeof in, 0);
            if (got < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
                set_raw(0);
                fprintf(stderr, "ssh: %s\n", strerror(errno));
                return EXIT_SSH_ERROR;
            }
            if (got == 0) {
                handle_events(x);
                if (x->result == -2) {
                    set_raw(0);
                    fputs("ssh: connection closed by the server\n", stderr);
                    return x->have_status ? x->status : EXIT_SSH_ERROR;
                }
                break;
            }
            if (got > 0 && ssh_feed(x->s, in, (size_t)got) != 0) {
                handle_events(x);   // anything the engine had said before it failed
                flush_out(x);       // a DISCONNECT, best effort
                set_raw(0);
                fprintf(stderr, "ssh: %s\n", ssh_error(x->s));
                return EXIT_SSH_ERROR;
            }
        }
        handle_events(x);
        if (x->result != -2)
            break;
        if (want_stdin && r > 0 && (p[1].revents & (POLLIN | POLLHUP)))
            read_stdin(x);
        push_stdin(x);
    }
    flush_out(x);   // a DISCONNECT the engine queued before the failure, best effort
    set_raw(0);
    return x->result;
}

int main(int argc, char **argv)
{
    char conf_user[SSH_ARGS_USER_MAX] = "", err[256];
    ssh_args_t a;
    ace_config_get("ssh", "user", "", conf_user, sizeof conf_user);
    if (ssh_args_parse(argc, argv, conf_user, &a, err, sizeof err) != 0) {
        fputs(err, stderr);
        return EXIT_SSH_ERROR;
    }
    is_tty = tcgetattr(0, &cooked_mode) == 0;
    if (!a.has_command && !is_tty)
        fputs("Pseudo-terminal will not be allocated because stdin is not a terminal.\n", stderr);

    session_t x;
    memset(&x, 0, sizeof x);
    x.args = &a;
    x.pty = !a.has_command && is_tty;
    x.stdin_open = 1;
    ssh_esc_init(&x.esc);
    terminal_size(&x.cols, &x.rows);

    x.fd = dial(a.host, a.port, x.addr, sizeof x.addr);
    if (x.fd < 0)
        return EXIT_SSH_ERROR;
    const char *term = getenv("TERM");
    ssh_opts_t o = {
        .user = a.user, .host = a.host, .command = a.has_command ? a.command : NULL,
        .pty = x.pty, .term = (term && term[0]) ? term : "xterm", .cols = x.cols, .rows = x.rows,
    };
    x.s = ssh_new(&o);
    if (x.s == NULL) {
        fputs("ssh: cannot start (out of memory or no entropy)\n", stderr);
        close(x.fd);
        return EXIT_SSH_ERROR;
    }
    int status = session(&x);
    ssh_free(x.s);
    close(x.fd);
    return status;
}
