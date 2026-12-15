// The service manager's wire format (task 3.14), shared by the client library
// (service_client.c) and init (programs/init). Private to them: programs use
// service.h. doc/internals/services.md describes it.
//
// Messages are text, without a terminating NUL:
//   request  "<reply-queue> <verb> [name]"     e.g. "/svc.12 start telnetd"
//   reply    "ok"                               done
//            "ok <service line>"                one service (status; list: one each)
//            "ok end"                           end of a list
//            "err <ERRNO-NAME>"                 e.g. "err ENOENT"
// A service line is "name state pid started restarts last_exit boot command";
// the command comes last because it holds spaces.
#pragma once

#include <stddef.h>

#include "service.h"

#define SERVICE_QUEUE        "/init"     // init's request queue
#define SERVICE_REPLY_QUEUE  "/svc.%d"   // the client's reply queue, by pid
#define SERVICE_QUEUE_NAME_MAX 31        // a queue name: "/" and up to 30 more
#define SERVICE_MSG_MAX      1024        // the default message size (both queues)
#define SERVICE_TIMEOUT_S    5           // how long a client waits for init

typedef enum { SERVICE_LIST, SERVICE_STATUS, SERVICE_START, SERVICE_STOP, SERVICE_RESTART } service_verb;

typedef struct {
    char reply_to[SERVICE_QUEUE_NAME_MAX + 1];
    service_verb verb;
    char name[SERVICE_NAME_MAX + 1];   // "" for list
} service_request;

typedef enum { SERVICE_REPLY_OK, SERVICE_REPLY_INFO, SERVICE_REPLY_END, SERVICE_REPLY_ERR } service_reply_kind;

typedef struct {
    service_reply_kind kind;
    service_info info;   // INFO
    int err;             // ERR: an errno value
} service_reply;

// 1 if name is a valid service name ([A-Za-z0-9_-], 1..SERVICE_NAME_MAX).
int service_name_ok(const char *name);

// Format into buf (size bytes; no NUL needed by the reader, but one is
// written when it fits). Return the message length, or -1 with errno EINVAL
// (bad name or queue name) or EMSGSIZE (buf too small).
int service_format_request(const service_request *r, char *buf, size_t size);
int service_format_reply(const service_reply *r, char *buf, size_t size);

// Parse len bytes. 0, or -1 with errno EINVAL (malformed, unknown verb, bad
// name). An unknown errno name in "err" parses as EIO.
int service_parse_request(const char *buf, size_t len, service_request *r);
int service_parse_reply(const char *buf, size_t len, service_reply *r);

// Errno values to and from their names ("ENOENT"); unknown ones: "EIO" / EIO.
const char *service_errno_name(int err);
int service_errno_from_name(const char *name);
