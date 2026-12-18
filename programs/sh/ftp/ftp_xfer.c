// ftp: shared operations of the one-shot and interactive parts (17.2b).
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "ftp_cli.h"
#include "ftp_fmt.h"

#define METER_MS 250

bool cli_quiet;
bool cli_verbose;

void cli_err(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fputs("ftp: ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
}

void cli_fail(const ftp_t *f, const char *what)
{
    const char *why = ftp_error(f);
    if (what != NULL && what[0] != '\0')
        cli_err("%s: %s", what, why[0] ? why : strerror(errno));
    else
        cli_err("%s", why[0] ? why : strerror(errno));
}

const char *cli_base_name(const char *path)
{
    const char *s = strrchr(path, '/');
    return s != NULL ? s + 1 : path;
}

// --- password

int cli_read_password(const char *user, char *out, size_t size)
{
    out[0] = '\0';
    if (!isatty(0))
        return 0;
    struct termios saved, quiet;
    int have = tcgetattr(0, &saved) == 0;
    if (have) {
        quiet = saved;
        quiet.c_lflag &= ~(tcflag_t)ECHO;
        tcsetattr(0, TCSANOW, &quiet);
    }
    fprintf(stderr, "Password for %s: ", user);
    fflush(stderr);
    char *r = fgets(out, (int)size, stdin);
    if (have)
        tcsetattr(0, TCSANOW, &saved);
    fputc('\n', stderr);
    if (r == NULL) {
        out[0] = '\0';
        return -1;
    }
    out[strcspn(out, "\r\n")] = '\0';
    return 0;
}

ftp_t *cli_open(const char *host, int port, const char *user, const char *pass)
{
    char pw[128];
    if (user != NULL && user[0] != '\0' && pass == NULL) {
        if (cli_read_password(user, pw, sizeof pw) != 0)
            return NULL;
        pass = pw;
    }
    char err[300];
    ftp_t *f = ftp_open(host, port, user, pass, 0, -1, err, sizeof err);
    memset(pw, 0, sizeof pw);
    if (f == NULL) {
        cli_err("%s", err);
        return NULL;
    }
    if (cli_verbose)
        ftp_set_trace(f, stderr);
    return f;
}

// --- progress meter

typedef struct {
    const char *name;
    bool show;
    long long start_ms, last_ms;
    bool drawn;
} meter_t;

static long long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

// "45.2K": bytes in B, K or M with one decimal (1K = 1024), like fetch's meter.
static void fmt_size(char *out, size_t size, long long n)
{
    if (n < 1024)
        snprintf(out, size, "%lldB", n);
    else if (n < 1024 * 1024)
        snprintf(out, size, "%lld.%lldK", n / 1024, n * 10 / 1024 % 10);
    else
        snprintf(out, size, "%lld.%lldM", n / (1024 * 1024), n * 10 / (1024 * 1024) % 10);
}

static int meter_cb(int64_t done, int64_t total, void *ctx)
{
    meter_t *m = ctx;
    if (!m->show)
        return 0;
    long long now = now_ms();
    if (now - m->last_ms < METER_MS)
        return 0;
    m->last_ms = now;
    char got[24], tot[24], rate[24], line[160];
    long long ms = now - m->start_ms;
    fmt_size(got, sizeof got, done);
    fmt_size(rate, sizeof rate, ms > 0 ? done * 1000 / ms : 0);
    if (total >= 0) {
        fmt_size(tot, sizeof tot, total);
        snprintf(line, sizeof line, "%.30s  %s / %s  %lld%%  %s/s", m->name, got, tot,
                 total > 0 ? (long long)(done * 100 / total) : 100, rate);
    } else {
        snprintf(line, sizeof line, "%.30s  %s  %s/s", m->name, got, rate);
    }
    fprintf(stderr, "\r%-70s", line);
    m->drawn = true;
    return 0;
}

static void meter_end(meter_t *m)
{
    if (m->drawn)
        fprintf(stderr, "\r%-70s\r", "");
}

static void meter_start(meter_t *m, const char *name, bool show)
{
    m->name = name;
    m->show = show && !cli_quiet && isatty(2);
    m->start_ms = m->last_ms = now_ms();
    m->drawn = false;
}

// --- operations

int cli_get(ftp_t *f, const char *remote, const char *local)
{
    bool to_stdout = strcmp(local, "-") == 0;
    int fd = 1;
    if (!to_stdout) {
        fd = open(local, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        if (fd < 0) {
            cli_err("%s: %s", local, strerror(errno));
            return -2;
        }
    }
    meter_t m;
    meter_start(&m, cli_base_name(remote), !to_stdout);
    int rc = ftp_get(f, remote, fd, meter_cb, &m);
    int e = errno;
    meter_end(&m);
    int ret = rc == 0 ? 0 : -1;
    if (!to_stdout) {
        if (close(fd) != 0 && ret == 0) {
            cli_err("%s: %s", local, strerror(errno));
            ret = -2;
        }
        if (ret != 0)
            unlink(local);
    }
    if (ret != -2)
        errno = e;
    return ret;
}

int cli_put(ftp_t *f, const char *local, const char *remote)
{
    int fd = open(local, O_RDONLY);
    if (fd < 0) {
        cli_err("%s: %s", local, strerror(errno));
        return -2;
    }
    meter_t m;
    meter_start(&m, cli_base_name(local), true);
    int rc = ftp_put(f, remote, fd, meter_cb, &m);
    int e = errno;
    meter_end(&m);
    close(fd);
    errno = e;
    return rc == 0 ? 0 : -1;
}

int cli_list(ftp_t *f, const char *path, bool long_form)
{
    ftp_entry *v;
    int n, skipped;
    if (ftp_list(f, path, &v, &n, &skipped) != 0)
        return -1;
    for (int i = 0; i < n; i++) {
        if (long_form) {
            char line[1024];
            if (ftp_fmt_long(&v[i], line, sizeof line) == 0)
                puts(line);
        } else {
            puts(v[i].name);
        }
    }
    ftp_entries_free(v, n);
    if (skipped > 0 && !cli_quiet)
        cli_err("%d listing line%s not understood", skipped, skipped == 1 ? "" : "s");
    return 0;
}
