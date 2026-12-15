// The service manager's client library: see service.h. Each call creates a
// reply queue /svc.<pid>, sends one request to init's queue /init and waits
// up to SERVICE_TIMEOUT_S for the reply (a list: one message per service,
// then "ok end").
#include "service.h"

#include <errno.h>
#include <mqueue.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "service_proto.h"

static int fail(int err)
{
    errno = err;
    return -1;
}

// One request; the replies go to out (up to max; list) or are checked for
// "ok" / an info line (out with max 1: status). Returns the number of
// service lines received, or -1 with errno.
static int call(service_verb verb, const char *name, service_info *out, int max)
{
    service_request req = { .verb = verb };
    snprintf(req.reply_to, sizeof req.reply_to, SERVICE_REPLY_QUEUE, (int)getpid());
    if (name != NULL) {
        if (!service_name_ok(name))
            return fail(EINVAL);
        strcpy(req.name, name);
    }
    char msg[SERVICE_MSG_MAX];
    int n = service_format_request(&req, msg, sizeof msg);
    if (n < 0)
        return -1;

    struct timespec deadline;
    clock_gettime(CLOCK_REALTIME, &deadline);
    deadline.tv_sec += SERVICE_TIMEOUT_S;

    // A queue left by an earlier process with our pid would hold stale replies.
    mqd_t in = mq_open(req.reply_to, O_CREAT | O_EXCL | O_RDONLY, 0600, NULL);
    if (in < 0 && errno == EEXIST) {
        mq_unlink(req.reply_to);
        in = mq_open(req.reply_to, O_CREAT | O_EXCL | O_RDONLY, 0600, NULL);
    }
    if (in < 0)
        return -1;
    int count = 0, err = 0;
    mqd_t to_init = mq_open(SERVICE_QUEUE, O_WRONLY);
    if (to_init < 0) {
        err = errno == ENOENT ? ECONNREFUSED : errno;
        goto done;
    }
    if (mq_timedsend(to_init, msg, (size_t)n, 0, &deadline) < 0) {
        err = errno;
        mq_close(to_init);
        goto done;
    }
    mq_close(to_init);

    for (;;) {
        ssize_t len = mq_timedreceive(in, msg, sizeof msg, NULL, &deadline);
        if (len < 0) {
            err = errno;
            break;
        }
        service_reply r;
        if (service_parse_reply(msg, (size_t)len, &r) < 0) {
            err = EIO;
            break;
        }
        if (r.kind == SERVICE_REPLY_ERR) {
            err = r.err;
            break;
        }
        if (r.kind == SERVICE_REPLY_INFO) {
            if (count < max)
                out[count] = r.info;
            count++;
            if (verb != SERVICE_LIST)
                break;
            continue;
        }
        break;   // "ok" or "ok end"
    }
done:
    mq_close(in);
    mq_unlink(req.reply_to);
    if (err != 0)
        return fail(err);
    return count < max ? count : max;
}

int service_list(service_info *out, int max)
{
    if (max < 0)
        return fail(EINVAL);
    return call(SERVICE_LIST, NULL, out, max);
}

int service_status(const char *name, service_info *out)
{
    int n = call(SERVICE_STATUS, name, out, 1);
    if (n < 0)
        return -1;
    return n == 1 ? 0 : fail(EIO);
}

int service_start(const char *name)
{
    return call(SERVICE_START, name, NULL, 0) < 0 ? -1 : 0;
}

int service_stop(const char *name)
{
    return call(SERVICE_STOP, name, NULL, 0) < 0 ? -1 : 0;
}

int service_restart(const char *name)
{
    return call(SERVICE_RESTART, name, NULL, 0) < 0 ? -1 : 0;
}
