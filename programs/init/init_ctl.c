// init's request queue: see init_ctl.h; the wire format is service_proto.h.
#include "init_ctl.h"

#include <errno.h>
#include <mqueue.h>
#include <stdio.h>
#include <string.h>

#include "init_service.h"
#include "service_proto.h"

static mqd_t requests = -1;

void ctl_open(void)
{
    // Default size: 10 messages of SERVICE_MSG_MAX bytes.
    requests = mq_open(SERVICE_QUEUE, O_CREAT | O_EXCL | O_RDONLY | O_NONBLOCK, 0600, NULL);
    if (requests < 0)
        fprintf(stderr, "init: queue %s: %s; services can't be controlled\n", SERVICE_QUEUE,
                strerror(errno));
}

// Send one reply; false (logged) if the client's queue is gone or full.
static bool reply(mqd_t to, const char *queue, const service_reply *r)
{
    char msg[SERVICE_MSG_MAX];
    int n = service_format_reply(r, msg, sizeof msg);
    if (n < 0 || mq_send(to, msg, (size_t)n, 0) != 0) {
        fprintf(stderr, "init: reply to %s: %s; skipped\n", queue, strerror(errno));
        return false;
    }
    return true;
}

static void answer(const service_request *req)
{
    // Do the work first: a client that went away doesn't undo a start.
    service_info list[SERVICE_MAX];
    int n = 0, err = 0;
    switch (req->verb) {
    case SERVICE_LIST:    n = svc_list(list, SERVICE_MAX); break;
    case SERVICE_STATUS:  err = svc_status(req->name, &list[0]); n = 1; break;
    case SERVICE_START:   err = svc_start(req->name); break;
    case SERVICE_STOP:    err = svc_stop(req->name); break;
    case SERVICE_RESTART: err = svc_restart(req->name); break;
    }

    mqd_t to = mq_open(req->reply_to, O_WRONLY | O_NONBLOCK);
    if (to < 0) {
        fprintf(stderr, "init: reply to %s: %s; skipped\n", req->reply_to, strerror(errno));
        return;
    }
    if (err != 0) {
        reply(to, req->reply_to, &(service_reply){ .kind = SERVICE_REPLY_ERR, .err = err });
    } else if (req->verb == SERVICE_LIST || req->verb == SERVICE_STATUS) {
        bool ok = true;
        for (int i = 0; i < n && ok; i++)
            ok = reply(to, req->reply_to, &(service_reply){ .kind = SERVICE_REPLY_INFO, .info = list[i] });
        if (ok && req->verb == SERVICE_LIST)
            reply(to, req->reply_to, &(service_reply){ .kind = SERVICE_REPLY_END });
    } else {
        reply(to, req->reply_to, &(service_reply){ .kind = SERVICE_REPLY_OK });
    }
    mq_close(to);
}

void ctl_poll(void)
{
    if (requests < 0)
        return;
    char msg[SERVICE_MSG_MAX];
    for (;;) {
        ssize_t len = mq_receive(requests, msg, sizeof msg, NULL);
        if (len < 0) {
            if (errno != EAGAIN)
                fprintf(stderr, "init: queue %s: %s\n", SERVICE_QUEUE, strerror(errno));
            return;
        }
        service_request req;
        if (service_parse_request(msg, (size_t)len, &req) < 0) {
            fprintf(stderr, "init: bad request on %s: '%.*s'\n", SERVICE_QUEUE,
                    len > 80 ? 80 : (int)len, msg);
            continue;
        }
        answer(&req);
    }
}
