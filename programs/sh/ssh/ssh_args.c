#include "ssh_args.h"

#include <stdio.h>
#include <string.h>

#define USAGE "usage: ssh [-p port] [-l user] [user@]host [command...]\n"

static int fail(char *err, size_t size, const char *fmt, const char *arg)
{
    snprintf(err, size, fmt, arg);
    return -1;
}

static int parse_port(const char *s)
{
    int v = 0;
    if (*s == '\0')
        return -1;
    for (; *s; s++) {
        if (*s < '0' || *s > '9' || (v = v * 10 + (*s - '0')) > 65535)
            return -1;
    }
    return v >= 1 ? v : -1;
}

// Copies s into out (size bytes); -1 when it does not fit.
static int copy(char *out, size_t size, const char *s)
{
    size_t n = strlen(s);
    if (n >= size)
        return -1;
    memcpy(out, s, n + 1);
    return 0;
}

int ssh_args_parse(int argc, char **argv, const char *conf_user, ssh_args_t *a, char *err, size_t err_size)
{
    memset(a, 0, sizeof *a);
    a->port = 22;
    const char *opt_user = NULL;
    int i = 1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1] != '\0'; i++) {
        const char *o = argv[i];
        if (strcmp(o, "--") == 0) {
            i++;
            break;
        }
        if (strcmp(o, "-p") == 0 || strcmp(o, "-l") == 0) {
            if (i + 1 >= argc)
                return fail(err, err_size, USAGE, "");
            const char *v = argv[++i];
            if (o[1] == 'p') {
                if ((a->port = parse_port(v)) < 0)
                    return fail(err, err_size, "ssh: bad port: %s\n", v);
            } else {
                opt_user = v;
            }
        } else {
            return fail(err, err_size, USAGE, "");
        }
    }
    if (i >= argc)
        return fail(err, err_size, USAGE, "");

    const char *target = argv[i++];
    const char *user = NULL, *host = target;
    char user_buf[SSH_ARGS_USER_MAX];
    const char *at = strrchr(target, '@');
    if (at != NULL) {
        size_t n = (size_t)(at - target);
        if (n >= sizeof user_buf)
            return fail(err, err_size, "ssh: user name too long: %s\n", target);
        memcpy(user_buf, target, n);
        user_buf[n] = '\0';
        user = user_buf;   // may be empty: handled below
        host = at + 1;
    }
    if (host[0] == '\0')
        return fail(err, err_size, USAGE, "");
    if (user == NULL || user[0] == '\0')
        user = opt_user;
    if (user == NULL || user[0] == '\0')
        user = conf_user;
    if (user == NULL || user[0] == '\0')
        return fail(err, err_size, "ssh: no user name: use user@host or config set ssh.user NAME\n", "");
    if (copy(a->user, sizeof a->user, user) != 0)
        return fail(err, err_size, "ssh: user name too long: %s\n", user);
    if (copy(a->host, sizeof a->host, host) != 0)
        return fail(err, err_size, "ssh: host name too long: %s\n", host);

    size_t len = 0;
    for (; i < argc; i++) {
        size_t n = strlen(argv[i]);
        if (len + n + 2 > sizeof a->command)
            return fail(err, err_size, "ssh: command too long%s\n", "");
        if (len > 0)
            a->command[len++] = ' ';
        memcpy(a->command + len, argv[i], n);
        len += n;
        a->command[len] = '\0';
        a->has_command = 1;
    }
    return 0;
}
