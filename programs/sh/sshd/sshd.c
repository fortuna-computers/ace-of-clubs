// sshd: an SSH server (task 14.12c). One process, one poll() loop over the listening socket
// and every session (a socket, the protocol engine from programs/lib/ssh/, and the shell or
// command on a pty or on pipes). Same shape as telnetd.
//
//   sshd [-p PORT]
//
// Login: an ssh-ed25519 key listed in $HOME/.ssh/authorized_keys (default /sd/home/.ssh), or
// remote.password. Host key: /sd/etc/ssh/ssh_host_ed25519_key, made on the first start.
// Settings: sshd.port (22), remote.password (optional), remote.allow. Runs in the foreground
// until killed.
#include <arpa/inet.h>
#include <ace/config.h>
#include <errno.h>
#include <dirent.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <pty.h>
#include <signal.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <monocypher-ed25519.h>

#include <net_util.h>
#include "fingerprint.h"
#include "hostkey_file.h"
#include "kex.h"
#include "remote.h"
#include "sftp.h"
#include "sshd_keys.h"
#include "sshd_proto.h"

#define MAX_SESSIONS   4
#define MAX_SLOTS      8           // the sessions, plus connections being turned away
#define SHELL_PATH     "/sys/sh/sh"
#define DEFAULT_TERM   "xterm-16color"
#define SD_DIR         "/sd"
#define SSH_DIR        "/sd/etc/ssh"
#define HOST_KEY       SSH_DIR "/ssh_host_ed25519_key"
#define HOST_KEY_PUB   HOST_KEY ".pub"
#define DEFAULT_HOME   "/sd/home"
#define KEYS_MAX       65536       // the largest authorized_keys read
#define RECV_SIZE      2048
#define OUT_CHUNK      1024        // child output taken per send
#define PTY_WRITE_MAX  64          // per write: a pty write waits for room
#define UNCONSUMED_MAX 131072      // client bytes fed to the engine but not yet written to the child
#define LOGIN_MS       60000
#define WRONG_PAUSE_MS 2000
#define CLOSE_GRACE_MS 5000
#define WATCH_MS       250         // how often a running child is checked for its exit
#define WATCH_FAST_MS  20          // the same once its output has ended
#define REAP_RETRY_MS  200
#define EXEC_LOG_MAX   80

enum { RD_OUT = 1, RD_ERR = 2, WR = 4 };   // what a polled fd is for

typedef struct {
    int active;
    int rejected;           // a connection turned away: only its DISCONNECT is flushed
    int sock;
    sshd_t *eng;
    char peer[16];
    uint32_t born;
    int logged_in;
    char key_comment[64];   // the authorized_keys line that let the client in
    // an answer to the login that waits for the pause after a wrong password
    int reply_pending, reply_ok;
    uint32_t reply_at;
    // what the client asked for before the shell or command
    int want_pty, cols, rows;
    char term[64];
    // the child
    int started, exited, status, finished;
    pid_t pid;
    int rd[2];              // child's stdout and stderr (the pty master for both streams' stream 0)
    int wr;                 // child's stdin (the pty master with a pty)
    // client -> child: the data of the last DATA event, not yet written
    const uint8_t *pend;
    size_t pend_len;
    size_t unconsumed;
    // child -> client: read, not yet taken by the engine
    uint8_t ob[OUT_CHUNK];
    size_t ob_len;
    int ob_stream;
    // an "sftp" subsystem replaces the child: the engine lives here
    sftp_t *sftp;
    int sftp_eof;           // the client has sent EOF
    int closing;            // only what is queued is sent, then the client hangs up (or CLOSE_GRACE_MS pass)
    uint32_t close_at;
} session_t;

static session_t *sessions;
static pid_t pending_reap[16];
static remote_conf_t conf;
static uint8_t host_sk[64], host_pk[32];
static char keys_path[256];

static void slog(const char *peer, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void slog(const char *peer, const char *fmt, ...)
{
    char msg[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    fprintf(stderr, "sshd: %s: %s\n", peer, msg);
}

// ---- Files ------------------------------------------------------------------------

// The whole file in a malloc'd, NUL-terminated buffer; NULL with errno set.
static char *read_file(const char *path, size_t max, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL)
        return NULL;
    char *buf = malloc(max + 1);
    if (buf == NULL) {
        fclose(f);
        errno = ENOMEM;
        return NULL;
    }
    size_t n = fread(buf, 1, max, f);
    int bad = ferror(f);
    fclose(f);
    if (bad) {
        free(buf);
        errno = EIO;
        return NULL;
    }
    buf[n] = '\0';
    *len = n;
    return buf;
}

static int write_file(const char *path, const char *text, size_t n)
{
    FILE *f = fopen(path, "wb");
    if (f == NULL)
        return -1;
    int ok = fwrite(text, 1, n, f) == n;
    if (fclose(f) != 0)
        ok = 0;
    return ok ? 0 : -1;
}

static int is_dir(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static int exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

// Loads the host key, or makes it on the first start. A key that is there but unreadable or
// corrupt is an error: it is never overwritten.
static int host_key_load(void)
{
    size_t n;
    char *text = read_file(HOST_KEY, HK_PRIVATE_MAX * 2, &n);
    if (text != NULL) {
        int r = hk_parse_private(text, n, host_sk, host_pk);
        free(text);
        if (r != 0) {
            fprintf(stderr, "sshd: %s is not an unencrypted OpenSSH ed25519 key\n", HOST_KEY);
            return -1;
        }
        return 0;
    }
    if (exists(HOST_KEY)) {
        fprintf(stderr, "sshd: can't read %s: %s\n", HOST_KEY, strerror(errno));
        return -1;
    }
    uint8_t seed[32];
    char priv[HK_PRIVATE_MAX], pub[HK_PUBLIC_MAX];
    if (getentropy(seed, sizeof seed) != 0) {
        fprintf(stderr, "sshd: getentropy: %s\n", strerror(errno));
        return -1;
    }
    crypto_ed25519_key_pair(host_sk, host_pk, seed);
    crypto_wipe(seed, sizeof seed);
    int pn = hk_format_private(host_sk, host_pk, "sshd@ace-of-clubs", priv, sizeof priv);
    int un = hk_format_public(host_pk, "sshd@ace-of-clubs", pub, sizeof pub);
    if (pn < 0 || un < 0) {
        fprintf(stderr, "sshd: can't format the host key\n");
        return -1;
    }
    mkdir("/sd/etc", 0755);   // exists or not: the next call says
    mkdir(SSH_DIR, 0755);
    if (write_file(HOST_KEY, priv, (size_t)pn) != 0 || write_file(HOST_KEY_PUB, pub, (size_t)un) != 0) {
        fprintf(stderr, "sshd: can't write %s: %s\n", HOST_KEY, strerror(errno));
        return -1;
    }
    fprintf(stderr, "sshd: made a new host key in %s\n", HOST_KEY);
    return 0;
}

// ---- Login ------------------------------------------------------------------------

// Is the blob in authorized_keys? Read at each try, so an edit applies at once.
static int key_authorized(const uint8_t *blob, size_t n, char *comment, size_t cap, const char *peer)
{
    size_t len;
    char *text = read_file(keys_path, KEYS_MAX, &len);
    if (text == NULL)
        return 0;   // no file: only the password can log in
    int skipped = 0;
    int found = ak_find(text, len, blob, n, comment, cap, &skipped);
    free(text);
    if (skipped > 0)
        slog(peer, "%s: %d line(s) with options skipped (options are not supported)", keys_path, skipped);
    return found;
}

static void auth_reply_now(session_t *s, int ok)
{
    sshd_auth_reply(s->eng, ok != 0);
}

// ---- Children ---------------------------------------------------------------------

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

static void close_child_fds(session_t *s)
{
    if (s->wr >= 0 && s->wr != s->rd[0])
        close(s->wr);
    for (int i = 0; i < 2; i++)
        if (s->rd[i] >= 0)
            close(s->rd[i]);
    s->wr = s->rd[0] = s->rd[1] = -1;
}

// Starts sh (or sh -c cmd) on a pty or on three pipes. 0, or -1 (logged).
static int start_child(session_t *s, const char *cmd)
{
    int slave = -1, in[2] = { -1, -1 }, out[2] = { -1, -1 }, err[2] = { -1, -1 };
    int sin_fd, sout_fd, serr_fd;
    if (s->want_pty) {
        struct winsize ws = { .ws_row = (unsigned short)s->rows, .ws_col = (unsigned short)s->cols };
        int master;
        if (openpty(&master, &slave, NULL, NULL, &ws) < 0) {
            slog(s->peer, "openpty: %s", strerror(errno));
            return -1;
        }
        s->wr = s->rd[0] = master;
        sin_fd = sout_fd = serr_fd = slave;
        setenv("TERM", s->term[0] ? s->term : DEFAULT_TERM, 1);
    } else {
        if (pipe(in) < 0 || pipe(out) < 0 || pipe(err) < 0) {
            slog(s->peer, "pipe: %s", strerror(errno));
            for (int i = 0; i < 2; i++) {
                if (in[i] >= 0) close(in[i]);
                if (out[i] >= 0) close(out[i]);
                if (err[i] >= 0) close(err[i]);
            }
            return -1;
        }
        sin_fd = in[0];
        sout_fd = out[1];
        serr_fd = err[1];
    }
    posix_spawn_file_actions_t fa;
    posix_spawnattr_t at;
    posix_spawn_file_actions_init(&fa);
    posix_spawnattr_init(&at);
    posix_spawn_file_actions_adddup2(&fa, sin_fd, 0);
    posix_spawn_file_actions_adddup2(&fa, sout_fd, 1);
    posix_spawn_file_actions_adddup2(&fa, serr_fd, 2);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&at, 0);   // its own group: the pty's foreground job
    char *argv_shell[] = { "sh", NULL };
    char *argv_cmd[] = { "sh", "-c", (char *)cmd, NULL };
    int e = posix_spawn(&s->pid, SHELL_PATH, &fa, &at, cmd ? argv_cmd : argv_shell, environ);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&at);
    if (s->want_pty) {
        close(slave);
    } else {
        close(in[0]);
        close(out[1]);
        close(err[1]);
    }
    if (e != 0) {
        slog(s->peer, "can't run %s: %s", SHELL_PATH, strerror(e));
        if (s->want_pty) {
            close(s->wr);
        } else {
            close(in[1]);
            close(out[0]);
            close(err[0]);
        }
        s->wr = s->rd[0] = s->rd[1] = -1;
        s->pid = 0;
        return -1;
    }
    if (!s->want_pty) {
        s->wr = in[1];
        s->rd[0] = out[0];
        s->rd[1] = err[0];
    }
    s->started = 1;
    return 0;
}

// ---- SFTP files ---------------------------------------------------------------------
// The engine's file calls are the system's own (paths are canonical and absolute).

static int fs_open(void *c, const char *p, int fl, int m) { (void)c; return open(p, fl, m); }
static int fs_close(void *c, int fd) { (void)c; return close(fd); }
static off_t fs_lseek(void *c, int fd, off_t o, int w) { (void)c; return lseek(fd, o, w); }
static ssize_t fs_read(void *c, int fd, void *b, size_t n) { (void)c; return read(fd, b, n); }
static ssize_t fs_write(void *c, int fd, const void *b, size_t n) { (void)c; return write(fd, b, n); }
static int fs_stat(void *c, const char *p, struct stat *st) { (void)c; return stat(p, st); }
static void *fs_opendir(void *c, const char *p) { (void)c; return opendir(p); }
static const char *fs_readdir(void *c, void *d)
{
    struct dirent *e = readdir(d);
    (void)c;
    return e ? e->d_name : NULL;
}
static int fs_closedir(void *c, void *d) { (void)c; return closedir(d); }
static int fs_unlink(void *c, const char *p) { (void)c; return unlink(p); }
static int fs_mkdir(void *c, const char *p) { (void)c; return mkdir(p, 0755); }
static int fs_rmdir(void *c, const char *p) { (void)c; return rmdir(p); }
static int fs_rename(void *c, const char *a, const char *b) { (void)c; return rename(a, b); }

static const sftp_fs_t sftp_fs = { NULL, fs_open, fs_close, fs_lseek, fs_read, fs_write, fs_stat, fs_opendir,
                                   fs_readdir, fs_closedir, fs_unlink, fs_mkdir, fs_rmdir, fs_rename };

// ---- Session ----------------------------------------------------------------------

static void begin_closing(session_t *s, uint32_t now, const char *why)
{
    if (s->closing)
        return;
    s->closing = 1;
    s->close_at = now + CLOSE_GRACE_MS;
    s->pend_len = 0;
    close_child_fds(s);
    slog(s->peer, "%s", why);
}

static void session_close(session_t *s, const char *why)
{
    slog(s->peer, "%s", why);
    close(s->sock);
    close_child_fds(s);
    if (s->pid > 0 && !s->exited) {
        if (!s->want_pty)
            kill(s->pid, SIGTERM);   // a pty's shell gets the hang-up from the closed master
        if (waitpid(s->pid, NULL, WNOHANG) == 0) {
            size_t i;
            for (i = 0; i < sizeof pending_reap / sizeof pending_reap[0]; i++) {
                if (pending_reap[i] == 0) {
                    pending_reap[i] = s->pid;
                    break;
                }
            }
            if (i == sizeof pending_reap / sizeof pending_reap[0])
                slog(s->peer, "process %d is not reaped (table full)", (int)s->pid);
        }
    }
    sftp_free(s->sftp);
    sshd_free(s->eng);
    memset(s, 0, sizeof *s);
}

static void handle_event(session_t *s, const sshd_event_t *ev, uint32_t now)
{
    switch (ev->type) {
    case SSHD_EV_AUTH_PASSWORD: {
        size_t pl = strlen(conf.password);
        int ok = pl > 0 && remote_secure_equal((const char *)ev->data, ev->len, conf.password, pl);
        if (ok) {
            auth_reply_now(s, 1);
        } else {
            slog(s->peer, "login failed: password (user '%s')", ev->user);
            s->reply_pending = 1;   // the answer waits out the pause
            s->reply_ok = 0;
            s->reply_at = now + WRONG_PAUSE_MS;
        }
        break;
    }
    case SSHD_EV_AUTH_KEY: {
        char comment[sizeof s->key_comment];
        int ok = key_authorized(ev->data, ev->len, comment, sizeof comment, s->peer);
        if (ok && ev->has_sig)
            memcpy(s->key_comment, comment, sizeof comment);
        if (!ok && ev->has_sig)
            slog(s->peer, "login failed: publickey (user '%s')", ev->user);
        auth_reply_now(s, ok);
        break;
    }
    case SSHD_EV_AUTH_OK:
        s->logged_in = 1;
        if (strcmp(ev->text, "publickey") == 0)
            slog(s->peer, "login OK: publickey%s%s (user '%s')", s->key_comment[0] ? " " : "", s->key_comment, ev->user);
        else
            slog(s->peer, "login OK: %s (user '%s')", ev->text, ev->user);
        break;
    case SSHD_EV_PTY:
        s->want_pty = 1;
        snprintf(s->term, sizeof s->term, "%s", ev->text);
        s->cols = ev->cols > 0 ? ev->cols : 80;   // a client with no terminal says 0x0, which openpty refuses
        s->rows = ev->rows > 0 ? ev->rows : 24;
        break;
    case SSHD_EV_SHELL:
    case SSHD_EV_EXEC: {
        const char *cmd = ev->type == SSHD_EV_EXEC ? ev->text : NULL;
        if (cmd)
            slog(s->peer, "session: exec %.*s%s", EXEC_LOG_MAX, cmd, strlen(cmd) > EXEC_LOG_MAX ? "..." : "");
        else
            slog(s->peer, "session: shell%s", s->want_pty ? " (pty)" : "");
        if (s->started || start_child(s, cmd) < 0) {
            static const char msg[] = "sshd: can't start the session (see the log)\r\n";
            sshd_send(s->eng, 1, (const uint8_t *)msg, sizeof msg - 1);
            sshd_exit_status(s->eng, 1);
            sshd_send_eof(s->eng);
            sshd_close_channel(s->eng);
            s->finished = 1;   // the client's CLOSE ends it, as after a command
            s->close_at = now + CLOSE_GRACE_MS;
        }
        break;
    }
    case SSHD_EV_SUBSYSTEM:
        if (strcmp(ev->text, "sftp") == 0 && !s->started && !s->sftp) {
            const char *home = getenv("HOME");
            s->sftp = sftp_new(&sftp_fs, home && home[0] == '/' ? home : DEFAULT_HOME);
            if (s->sftp) {
                slog(s->peer, "session: sftp");
                sshd_request_reply(s->eng, true);
                break;
            }
            slog(s->peer, "sftp: out of memory");
        } else {
            slog(s->peer, "subsystem '%s' refused", ev->text);
        }
        sshd_request_reply(s->eng, false);
        break;
    case SSHD_EV_WINDOW:
        if (ev->cols <= 0 || ev->rows <= 0)
            break;
        s->cols = ev->cols;
        s->rows = ev->rows;
        if (s->started && s->want_pty && s->wr >= 0) {
            struct winsize ws = { .ws_row = (unsigned short)ev->rows, .ws_col = (unsigned short)ev->cols };
            if (ioctl(s->wr, TIOCSWINSZ, &ws) < 0)
                slog(s->peer, "TIOCSWINSZ %dx%d: %s", ev->cols, ev->rows, strerror(errno));
        }
        break;
    case SSHD_EV_DATA:
        if ((s->started && s->wr >= 0) || s->sftp) {
            s->pend = ev->data;
            s->pend_len = ev->len;
        }
        break;
    case SSHD_EV_EOF:
        if (s->sftp)
            s->sftp_eof = 1;
        if (!s->want_pty && s->wr >= 0) {   // with a pty the client's EOF is ignored, as OpenSSH does
            close(s->wr);
            s->wr = -1;
        }
        break;
    case SSHD_EV_CLOSED:
        begin_closing(s, now, ev->text && ev->text[0] ? ev->text : "closed");
        break;
    }
}

// Moves the client's bytes into the SFTP engine and its answers out to the client, as far
// as both go; at the client's EOF, once all is out, ends the channel.
static void sftp_pump(session_t *s, uint32_t now)
{
    int moved = 1;
    while (moved && !s->finished && !s->closing) {
        moved = 0;
        const uint8_t *out;
        size_t n = sftp_output(s->sftp, &out);
        if (n > 0) {
            size_t sent = sshd_send(s->eng, 0, out, n);
            if (sent > 0) {
                sftp_output_done(s->sftp, sent);
                moved = 1;
            }
        }
        if (s->pend_len > 0) {
            ssize_t took = sftp_feed(s->sftp, s->pend, s->pend_len);
            if (took < 0) {
                slog(s->peer, "sftp: broken request stream");
                sshd_disconnect(s->eng, "sftp protocol error");
                begin_closing(s, now, "closing");
                return;
            }
            if (took > 0) {
                s->pend += took;
                s->pend_len -= (size_t)took;
                moved = 1;
            }
        }
    }
    const uint8_t *none;
    if (s->sftp_eof && s->pend_len == 0 && sftp_output(s->sftp, &none) == 0 && !s->finished && !s->closing) {
        s->finished = 1;
        slog(s->peer, "sftp: done");
        sshd_exit_status(s->eng, 0);
        sshd_send_eof(s->eng);
        sshd_close_channel(s->eng);
        s->close_at = now + CLOSE_GRACE_MS;
    }
}

// Handles the engine's events, one DATA at a time (the next waits until it is written).
static void pump(session_t *s, uint32_t now)
{
    sshd_event_t ev;
    for (;;) {
        if (s->sftp)
            sftp_pump(s, now);
        if (!(s->pend_len == 0 && !s->closing && sshd_next_event(s->eng, &ev)))
            break;
        handle_event(s, &ev, now);
    }
    if (s->pend_len == 0)
        s->unconsumed = 0;
}

static void flush_ob(session_t *s)
{
    if (s->ob_len == 0)
        return;
    size_t n = sshd_send(s->eng, s->ob_stream, s->ob, s->ob_len);
    memmove(s->ob, s->ob + n, s->ob_len - n);
    s->ob_len -= n;
}

static int output_pending(session_t *s)
{
    const uint8_t *p;
    return sshd_output(s->eng, &p) > 0;
}

// May the child's output be read? Only with nothing waiting, so a slow client holds a fast
// program back instead of filling the memory.
static int can_read_child(session_t *s)
{
    return s->started && !s->finished && !s->closing && s->ob_len == 0 && !output_pending(s);
}

// The child has ended and everything it wrote is out: tell the client.
static void try_finish(session_t *s, uint32_t now)
{
    if (!s->started || s->finished || s->closing || !s->exited || s->ob_len > 0)
        return;
    for (int i = 0; i < 2; i++) {
        if (s->rd[i] >= 0) {
            struct pollfd p = { .fd = s->rd[i], .events = POLLIN };
            if (poll(&p, 1, 0) > 0)
                return;   // more to read (or the end of it): the loop reads it
        }
    }
    s->finished = 1;
    slog(s->peer, "exit status %d", s->status);
    close_child_fds(s);
    s->pend_len = 0;
    sshd_exit_status(s->eng, s->status);
    sshd_send_eof(s->eng);
    sshd_close_channel(s->eng);
    s->close_at = now + CLOSE_GRACE_MS;   // the client's CLOSE should come within this
}

static void check_child(session_t *s)
{
    int st;
    if (s->pid > 0 && !s->exited && waitpid(s->pid, &st, WNOHANG) == s->pid) {
        s->exited = 1;
        s->status = WEXITSTATUS(st);
    }
}

// Everything a session can do without waiting for a descriptor.
static void settle(session_t *s, uint32_t now)
{
    if (s->closing)
        return;
    if (!s->logged_in && (int32_t)(now - s->born) >= LOGIN_MS) {
        sshd_disconnect(s->eng, "login timed out");
        begin_closing(s, now, "login timed out");
        return;
    }
    if (s->reply_pending && (int32_t)(now - s->reply_at) >= 0) {
        s->reply_pending = 0;
        auth_reply_now(s, s->reply_ok);
    }
    check_child(s);
    if (s->finished && (int32_t)(now - s->close_at) >= 0) {
        sshd_disconnect(s->eng, "channel not closed");
        begin_closing(s, now, "the client did not close the channel");
        return;
    }
    flush_ob(s);
    pump(s, now);
    try_finish(s, now);
    if (sshd_done(s->eng))
        begin_closing(s, now, *sshd_error(s->eng) ? sshd_error(s->eng) : "closed");
}

static int session_timeout(const session_t *s, uint32_t now)
{
    uint32_t wait = UINT32_MAX;
    if (s->closing) {
        wait = s->close_at - now;
    } else {
        if (!s->logged_in)
            wait = s->born + LOGIN_MS - now;
        if (s->reply_pending && s->reply_at - now < wait)
            wait = s->reply_at - now;
        if (s->finished) {
            wait = s->close_at - now;
        } else if (s->started) {   // the child's exit is found by looking: quickly once its output has ended
            uint32_t watch = s->rd[0] < 0 && s->rd[1] < 0 ? WATCH_FAST_MS : WATCH_MS;
            if (wait > watch)
                wait = watch;
        }
    }
    if ((int32_t)wait < 0)
        wait = 0;
    return wait > (uint32_t)INT32_MAX ? -1 : (int)wait;
}

// ---- I/O --------------------------------------------------------------------------

static void read_socket(session_t *s, uint32_t now)
{
    uint8_t in[RECV_SIZE];
    ssize_t n = recv(s->sock, in, sizeof in, 0);
    if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) {
        session_close(s, n == 0 ? "closed" : "closed (socket error)");
        return;
    }
    if (n < 0)
        return;
    if (s->closing)
        return;   // read and dropped, so the close does not reset the DISCONNECT
    s->unconsumed += (size_t)n;
    if (sshd_feed(s->eng, in, (size_t)n) < 0) {
        slog(s->peer, "failed: %s", sshd_error(s->eng));
        begin_closing(s, now, "closing");
        return;
    }
    if (s->rejected) {
        if (memchr(in, '\n', (size_t)n) != NULL) {   // the version line is in: the DISCONNECT can go
            sshd_disconnect(s->eng, "too many sessions");
            begin_closing(s, now, "turned away");
        }
        return;
    }
    pump(s, now);
}

static void write_socket(session_t *s)
{
    const uint8_t *p;
    size_t n = sshd_output(s->eng, &p);
    if (n == 0)
        return;
    ssize_t w = send(s->sock, p, n, 0);
    if (w > 0)
        sshd_output_done(s->eng, (size_t)w);
    else if (w < 0 && errno != EAGAIN && errno != EINTR)
        session_close(s, "closed (socket error)");
}

// A read from the child; the end of it (or a pty's EIO) closes that side.
static void read_child(session_t *s, int which)
{
    uint8_t buf[OUT_CHUNK];
    ssize_t n = read(s->rd[which], buf, sizeof buf);
    if (n > 0) {
        s->ob_stream = which;
        memcpy(s->ob, buf, (size_t)n);
        s->ob_len = (size_t)n;
        flush_ob(s);
    } else if (n == 0 || (errno != EAGAIN && errno != EINTR)) {
        if (s->wr == s->rd[0])
            s->wr = -1;
        close(s->rd[which]);
        s->rd[which] = -1;
    }
}

static void write_child(session_t *s)
{
    size_t n = s->pend_len < PTY_WRITE_MAX ? s->pend_len : PTY_WRITE_MAX;
    ssize_t w = write(s->wr, s->pend, n);
    if (w > 0) {
        s->pend += w;
        s->pend_len -= (size_t)w;
    } else if (w < 0 && errno != EAGAIN && errno != EINTR) {
        s->pend_len = 0;   // the child has gone: what the client sent is dropped
        if (s->wr != s->rd[0])
            close(s->wr);
        s->wr = -1;
    }
}

// ---- Accepting --------------------------------------------------------------------

static session_t *free_slot(void)
{
    for (int i = 0; i < MAX_SLOTS; i++)
        if (!sessions[i].active)
            return &sessions[i];
    return NULL;
}

static int live_sessions(void)
{
    int n = 0;
    for (int i = 0; i < MAX_SLOTS; i++)
        if (sessions[i].active && !sessions[i].rejected)
            n++;
    return n;
}

static void accept_one(int listener)
{
    char ip[16];
    uint32_t peer;
    int fd = net_accept(listener, ip, &peer);
    if (fd < 0) {
        if (errno != EAGAIN && errno != EINTR)
            fprintf(stderr, "sshd: accept: %s\n", strerror(errno));
        return;
    }
    if (!remote_allowed(peer, conf.allow_any)) {
        slog(ip, "rejected: address not allowed");
        close(fd);
        return;
    }
    session_t *s = free_slot();
    if (s == NULL) {
        slog(ip, "rejected: too many connections");
        close(fd);
        return;
    }
    sshd_opts_t o = { .max_tries = 3 };
    memcpy(o.sk, host_sk, sizeof o.sk);
    memcpy(o.pk, host_pk, sizeof o.pk);
    sshd_t *eng = sshd_new(&o);
    if (eng == NULL) {
        slog(ip, "rejected: out of memory");
        close(fd);
        return;
    }
    memset(s, 0, sizeof *s);
    s->active = 1;
    s->sock = fd;
    s->eng = eng;
    s->wr = s->rd[0] = s->rd[1] = -1;
    s->born = net_now_ms();
    snprintf(s->peer, sizeof s->peer, "%s", ip);
    if (live_sessions() > MAX_SESSIONS) {   // this one counts: tell the client why, once it has said hello
        s->rejected = 1;   // (the engine sends a DISCONNECT only after the client's version line)
        s->born -= LOGIN_MS - CLOSE_GRACE_MS;   // a client that says nothing is dropped by the login timeout
        slog(ip, "rejected: too many sessions");
        return;
    }
    slog(ip, "connected");
}

static int listen_on(int port)
{
    int fd = net_listen_tcp(port, 4);
    if (fd < 0)
        fprintf(stderr, "sshd: bind to port %d failed: %s\n", port, strerror(errno));
    return fd;
}

// ---- The loop ---------------------------------------------------------------------

#define MAX_POLL (1 + 3 * MAX_SLOTS)

static void run(int listener)
{
    for (;;) {
        struct pollfd pf[MAX_POLL];
        session_t *owner[MAX_POLL];
        int what[MAX_POLL];   // 0: the socket; else a mask of RD_OUT, RD_ERR, WR
        int np = 0, timeout = -1;
        uint32_t now = net_now_ms();

        reap_pending();
        for (int i = 0; i < MAX_SLOTS; i++) {
            session_t *s = &sessions[i];
            if (!s->active)
                continue;
            settle(s, now);
            if (s->closing && (int32_t)(now - s->close_at) >= 0) {
                session_close(s, "closed");
                continue;
            }
            int t = session_timeout(s, now);
            if (t >= 0 && (timeout < 0 || t < timeout))
                timeout = t;
            short ev = output_pending(s) ? POLLOUT : 0;
            if (s->unconsumed < UNCONSUMED_MAX)
                ev |= POLLIN;
            pf[np] = (struct pollfd){ .fd = s->sock, .events = ev };
            owner[np] = s;
            what[np++] = 0;
            if (s->started && !s->closing && !s->finished) {
                int can = can_read_child(s);
                int fds[3] = { s->rd[0], s->rd[1], s->wr };
                int mask[3] = { RD_OUT, RD_ERR, WR };
                for (int k = 0; k < 3; k++) {   // the pty master is two of them: one entry
                    if (fds[k] < 0)
                        continue;
                    int dup = 0;
                    for (int j = 0; j < k; j++)
                        dup |= fds[j] == fds[k];
                    if (dup)
                        continue;
                    int m = 0;
                    for (int j = k; j < 3; j++)
                        if (fds[j] == fds[k])
                            m |= mask[j];
                    short e = 0;
                    if ((m & (RD_OUT | RD_ERR)) && can)
                        e |= POLLIN;
                    if ((m & WR) && s->pend_len > 0)
                        e |= POLLOUT;
                    if (e == 0)
                        continue;
                    pf[np] = (struct pollfd){ .fd = fds[k], .events = e };
                    owner[np] = s;
                    what[np++] = m;
                }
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
                fprintf(stderr, "sshd: poll: %s\n", strerror(errno));
            continue;
        }
        now = net_now_ms();
        for (int i = 0; i < nsessions; i++) {
            session_t *s = owner[i];
            short got = pf[i].revents;
            if (!s->active || got == 0)
                continue;
            if (what[i] == 0) {
                if (s->sock != pf[i].fd)
                    continue;
                if (got & POLLOUT)
                    write_socket(s);
                if (s->active && (got & (POLLIN | POLLHUP | POLLERR)))
                    read_socket(s, now);
            } else {
                int m = what[i];
                if ((m & RD_OUT) && s->rd[0] == pf[i].fd && (got & (POLLIN | POLLHUP | POLLERR)) && can_read_child(s))
                    read_child(s, 0);
                else if ((m & RD_ERR) && s->rd[1] == pf[i].fd && (got & (POLLIN | POLLHUP | POLLERR)) && can_read_child(s))
                    read_child(s, 1);
                if (s->active && s->wr == pf[i].fd && (m & WR) && (got & POLLOUT) && s->pend_len > 0)
                    write_child(s);
            }
            if (s->active)
                settle(s, now);
        }
        if (pf[nsessions].revents & POLLIN)
            accept_one(listener);
    }
}

static int usage(void)
{
    fprintf(stderr, "usage: sshd [-p PORT]\n");
    return 2;
}

int main(int argc, char **argv)
{
    int port = 22, port_set = 0;
    if (argc == 3 && strcmp(argv[1], "-p") == 0) {
        if (remote_parse_port(argv[2], &port) != 0)
            return usage();
        port_set = 1;
    } else if (argc != 1) {
        return usage();
    }

    if (remote_conf_load_opt("sshd", 22, &conf) != 0)
        return 1;
    if (!port_set)
        port = conf.port;

    if (!is_dir(SD_DIR)) {
        fprintf(stderr, "sshd: no SD card (%s): the host key and the keys are kept there\n", SD_DIR);
        return 1;
    }
    const char *home = getenv("HOME");
    snprintf(keys_path, sizeof keys_path, "%s/.ssh/authorized_keys", home && *home ? home : DEFAULT_HOME);
    if (conf.password[0] == '\0' && !exists(keys_path)) {
        fprintf(stderr, "sshd: no way to log in: set a password (config set remote.password ...) or list a key in %s\n",
                keys_path);
        return 1;
    }
    if (host_key_load() != 0)
        return 1;

    sessions = calloc(MAX_SLOTS, sizeof *sessions);
    if (sessions == NULL) {
        fprintf(stderr, "sshd: out of memory\n");
        return 1;
    }
    memset(pending_reap, 0, sizeof pending_reap);
    if (home == NULL || chdir(home) != 0)
        chdir("/");   // the shells start here

    int listener = listen_on(port);
    if (listener < 0)
        return 1;
    uint8_t blob[64];
    char fp[FINGERPRINT_LEN];
    int bn = hostkey_blob(host_pk, blob, sizeof blob);
    if (bn > 0)
        fingerprint(blob, (size_t)bn, fp);
    else
        strcpy(fp, "?");
    fprintf(stderr, "sshd: listening on port %d, host key %s\n", port, fp);
    run(listener);
    return 0;
}
