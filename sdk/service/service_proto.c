// The service manager's wire format: see service_proto.h.
#include "service_proto.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const verb_names[] = {
    [SERVICE_LIST] = "list", [SERVICE_STATUS] = "status", [SERVICE_START] = "start",
    [SERVICE_STOP] = "stop", [SERVICE_RESTART] = "restart",
};
#define VERBS (int)(sizeof verb_names / sizeof verb_names[0])

static const char *const state_names[] = {
    [SERVICE_STOPPED] = "stopped", [SERVICE_RUNNING] = "running",
    [SERVICE_WAITING] = "waiting", [SERVICE_FAILED] = "failed",
};
#define STATES (int)(sizeof state_names / sizeof state_names[0])

// The errors a reply may carry: the library's own, and what a spawn fails with.
static const struct { int err; const char *name; } errnos[] = {
    { ENOENT, "ENOENT" }, { EALREADY, "EALREADY" }, { EINVAL, "EINVAL" },
    { ECONNREFUSED, "ECONNREFUSED" }, { ETIMEDOUT, "ETIMEDOUT" }, { EIO, "EIO" },
    { ENOEXEC, "ENOEXEC" }, { ENOMEM, "ENOMEM" }, { EACCES, "EACCES" },
    { ENOTDIR, "ENOTDIR" }, { EAGAIN, "EAGAIN" }, { ENOSPC, "ENOSPC" },
    { EBUSY, "EBUSY" }, { EMFILE, "EMFILE" }, { ENFILE, "ENFILE" },
    { ENAMETOOLONG, "ENAMETOOLONG" }, { E2BIG, "E2BIG" }, { ENOTSUP, "ENOTSUP" },
};
#define ERRNOS (int)(sizeof errnos / sizeof errnos[0])

const char *service_state_name(service_state s)
{
    return (int)s >= 0 && (int)s < STATES ? state_names[s] : "unknown";
}

const char *service_errno_name(int err)
{
    for (int i = 0; i < ERRNOS; i++)
        if (errnos[i].err == err)
            return errnos[i].name;
    return "EIO";
}

int service_errno_from_name(const char *name)
{
    for (int i = 0; i < ERRNOS; i++)
        if (strcmp(errnos[i].name, name) == 0)
            return errnos[i].err;
    return EIO;
}

int service_name_ok(const char *name)
{
    size_t n = strlen(name);
    if (n == 0 || n > SERVICE_NAME_MAX)
        return 0;
    for (size_t i = 0; i < n; i++) {
        char c = name[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '_' || c == '-'))
            return 0;
    }
    return 1;
}

static int queue_name_ok(const char *q)
{
    size_t n = strlen(q);
    return q[0] == '/' && n >= 2 && n <= SERVICE_QUEUE_NAME_MAX && strpbrk(q + 1, "/ ") == NULL;
}

static int fail(int err)
{
    errno = err;
    return -1;
}

// snprintf's result as a message length.
static int fitted(int n, size_t size)
{
    if (n < 0)
        return fail(EINVAL);
    if ((size_t)n >= size)
        return fail(EMSGSIZE);
    return n;
}

int service_format_request(const service_request *r, char *buf, size_t size)
{
    if ((int)r->verb < 0 || (int)r->verb >= VERBS || !queue_name_ok(r->reply_to))
        return fail(EINVAL);
    if (r->verb == SERVICE_LIST)
        return fitted(snprintf(buf, size, "%s list", r->reply_to), size);
    if (!service_name_ok(r->name))
        return fail(EINVAL);
    return fitted(snprintf(buf, size, "%s %s %s", r->reply_to, verb_names[r->verb], r->name), size);
}

int service_format_reply(const service_reply *r, char *buf, size_t size)
{
    switch (r->kind) {
    case SERVICE_REPLY_OK:
        return fitted(snprintf(buf, size, "ok"), size);
    case SERVICE_REPLY_END:
        return fitted(snprintf(buf, size, "ok end"), size);
    case SERVICE_REPLY_ERR:
        return fitted(snprintf(buf, size, "err %s", service_errno_name(r->err)), size);
    case SERVICE_REPLY_INFO: {
        const service_info *s = &r->info;
        if (!service_name_ok(s->name) || (int)s->state < 0 || (int)s->state >= STATES)
            return fail(EINVAL);
        return fitted(snprintf(buf, size, "ok %s %s %d %lld %d %d %d %s", s->name,
                               state_names[s->state], s->pid, (long long)s->started,
                               s->restarts, s->last_exit, s->boot ? 1 : 0, s->command),
                      size);
    }
    }
    return fail(EINVAL);
}

// A NUL-terminated copy of a message, for strtok_r and friends.
static int copy_msg(char *dst, const char *buf, size_t len)
{
    if (len >= SERVICE_MSG_MAX || memchr(buf, '\0', len) != NULL)
        return fail(EINVAL);
    memcpy(dst, buf, len);
    dst[len] = '\0';
    return 0;
}

// The next space-separated word of *p (advanced past it), or NULL.
static char *word(char **p)
{
    char *s = *p;
    while (*s == ' ')
        s++;
    if (*s == '\0')
        return NULL;
    char *end = strchr(s, ' ');
    if (end != NULL) {
        *end = '\0';
        *p = end + 1;
    } else {
        *p = s + strlen(s);
    }
    return s;
}

int service_parse_request(const char *buf, size_t len, service_request *r)
{
    char text[SERVICE_MSG_MAX], *p = text;
    if (copy_msg(text, buf, len) < 0)
        return -1;
    *r = (service_request){ 0 };
    char *q = word(&p), *verb = word(&p), *name = word(&p);
    if (q == NULL || verb == NULL || word(&p) != NULL || !queue_name_ok(q))
        return fail(EINVAL);
    strcpy(r->reply_to, q);
    int v = 0;
    while (v < VERBS && strcmp(verb_names[v], verb) != 0)
        v++;
    if (v == VERBS)
        return fail(EINVAL);
    r->verb = (service_verb)v;
    if (r->verb == SERVICE_LIST)
        return name == NULL ? 0 : fail(EINVAL);
    if (name == NULL || !service_name_ok(name))
        return fail(EINVAL);
    strcpy(r->name, name);
    return 0;
}

// A decimal integer word in [lo, hi].
static int number(char **p, long long lo, long long hi, long long *out)
{
    char *w = word(p), *end;
    if (w == NULL)
        return -1;
    errno = 0;
    long long v = strtoll(w, &end, 10);
    if (*end != '\0' || errno != 0 || v < lo || v > hi)
        return -1;
    *out = v;
    return 0;
}

static int parse_info(char *p, service_info *s)
{
    char *name = word(&p), *state = word(&p);
    long long pid, started, restarts, last_exit, boot;
    if (name == NULL || state == NULL || !service_name_ok(name) ||
        number(&p, 0, 0x7fffffff, &pid) < 0 || number(&p, 0, 0x7fffffffffffffffLL, &started) < 0 ||
        number(&p, 0, 0x7fffffff, &restarts) < 0 || number(&p, -1, 255, &last_exit) < 0 ||
        number(&p, 0, 1, &boot) < 0)
        return -1;
    int st = 0;
    while (st < STATES && strcmp(state_names[st], state) != 0)
        st++;
    while (*p == ' ')
        p++;
    if (st == STATES || *p == '\0' || strlen(p) > SERVICE_CMD_MAX)
        return -1;
    strcpy(s->name, name);
    strcpy(s->command, p);
    s->state = (service_state)st;
    s->pid = (int)pid;
    s->started = (time_t)started;
    s->restarts = (int)restarts;
    s->last_exit = (int)last_exit;
    s->boot = boot != 0;
    return 0;
}

int service_parse_reply(const char *buf, size_t len, service_reply *r)
{
    char text[SERVICE_MSG_MAX], *p = text;
    if (copy_msg(text, buf, len) < 0)
        return -1;
    *r = (service_reply){ 0 };
    char *head = word(&p);
    if (head != NULL && strcmp(head, "err") == 0) {
        char *name = word(&p);
        if (name == NULL || word(&p) != NULL)
            return fail(EINVAL);
        r->kind = SERVICE_REPLY_ERR;
        r->err = service_errno_from_name(name);
        return 0;
    }
    if (head == NULL || strcmp(head, "ok") != 0)
        return fail(EINVAL);
    while (*p == ' ')
        p++;
    if (*p == '\0') {
        r->kind = SERVICE_REPLY_OK;
        return 0;
    }
    if (strcmp(p, "end") == 0) {
        r->kind = SERVICE_REPLY_END;
        return 0;
    }
    r->kind = SERVICE_REPLY_INFO;
    return parse_info(p, &r->info) == 0 ? 0 : fail(EINVAL);
}
