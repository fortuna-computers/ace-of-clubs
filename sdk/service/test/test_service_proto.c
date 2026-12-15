// Host unit tests for the service manager's wire format (service_proto.c).
// Run with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "service_proto.h"

static char buf[SERVICE_MSG_MAX];

static void test_requests_round_trip(void)
{
    for (int v = SERVICE_LIST; v <= SERVICE_RESTART; v++) {
        service_request r = { .reply_to = "/svc.12", .verb = (service_verb)v }, o;
        if (v != SERVICE_LIST)
            strcpy(r.name, "telnet_d-2");
        int n = service_format_request(&r, buf, sizeof buf);
        assert(n > 0 && (size_t)n == strlen(buf));
        assert(service_parse_request(buf, (size_t)n, &o) == 0);
        assert(o.verb == r.verb && strcmp(o.reply_to, "/svc.12") == 0);
        assert(strcmp(o.name, r.name) == 0);
    }
    service_request r = { .reply_to = "/svc.7", .verb = SERVICE_START, .name = "httpd" };
    assert(service_format_request(&r, buf, sizeof buf) == 18);
    assert(strcmp(buf, "/svc.7 start httpd") == 0);
}

static void test_bad_requests(void)
{
    service_request r = { .reply_to = "/svc.1", .verb = SERVICE_STOP };
    const char *bad_names[] = { "", "a.b", "a b", "sixteen_letters_", "é" };
    for (size_t i = 0; i < sizeof bad_names / sizeof bad_names[0]; i++) {
        strcpy(r.name, bad_names[i]);
        errno = 0;
        assert(service_format_request(&r, buf, sizeof buf) == -1 && errno == EINVAL);
    }
    strcpy(r.name, "fifteen_letters");   // the longest name
    assert(service_format_request(&r, buf, sizeof buf) > 0);
    assert(service_format_request(&r, buf, 10) == -1 && errno == EMSGSIZE);
    r = (service_request){ .reply_to = "svc", .verb = SERVICE_LIST };
    assert(service_format_request(&r, buf, sizeof buf) == -1 && errno == EINVAL);

    service_request o;
    const char *bad[] = {
        "", "/svc.1", "/svc.1 kill telnetd", "/svc.1 start", "/svc.1 start a.b",
        "/svc.1 start sixteen_letters_", "/svc.1 list x", "/svc.1 start a b", "svc start a",
        "/a/b start a",
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        errno = 0;
        assert(service_parse_request(bad[i], strlen(bad[i]), &o) == -1 && errno == EINVAL);
    }
    // A message with a NUL inside, and one too long to be a message.
    assert(service_parse_request("/svc.1 list\0x", 13, &o) == -1);
    static char big[SERVICE_MSG_MAX + 8];
    memset(big, 'a', sizeof big);
    assert(service_parse_request(big, sizeof big, &o) == -1);
}

static void test_replies_round_trip(void)
{
    service_reply r = { .kind = SERVICE_REPLY_OK }, o;
    int n = service_format_reply(&r, buf, sizeof buf);
    assert(n == 2 && service_parse_reply(buf, 2, &o) == 0 && o.kind == SERVICE_REPLY_OK);

    r.kind = SERVICE_REPLY_END;
    n = service_format_reply(&r, buf, sizeof buf);
    assert(strcmp(buf, "ok end") == 0);
    assert(service_parse_reply(buf, (size_t)n, &o) == 0 && o.kind == SERVICE_REPLY_END);

    int errs[] = { ENOENT, EALREADY, EINVAL, ECONNREFUSED, ETIMEDOUT, ENOEXEC, ENOMEM };
    for (size_t i = 0; i < sizeof errs / sizeof errs[0]; i++) {
        r = (service_reply){ .kind = SERVICE_REPLY_ERR, .err = errs[i] };
        n = service_format_reply(&r, buf, sizeof buf);
        assert(service_parse_reply(buf, (size_t)n, &o) == 0);
        assert(o.kind == SERVICE_REPLY_ERR && o.err == errs[i]);
    }
    r = (service_reply){ .kind = SERVICE_REPLY_ERR, .err = ENOENT };
    service_format_reply(&r, buf, sizeof buf);
    assert(strcmp(buf, "err ENOENT") == 0);

    // A command with spaces (and two in a row), and every field.
    r = (service_reply){ .kind = SERVICE_REPLY_INFO,
                         .info = { .name = "telnetd", .command = "/sys/sh/telnetd -p  2323",
                                   .state = SERVICE_WAITING, .pid = 0, .started = 1765000000,
                                   .restarts = 3, .last_exit = 143, .boot = true } };
    n = service_format_reply(&r, buf, sizeof buf);
    assert(strcmp(buf, "ok telnetd waiting 0 1765000000 3 143 1 /sys/sh/telnetd -p  2323") == 0);
    assert(service_parse_reply(buf, (size_t)n, &o) == 0 && o.kind == SERVICE_REPLY_INFO);
    assert(strcmp(o.info.name, "telnetd") == 0 && o.info.state == SERVICE_WAITING);
    assert(strcmp(o.info.command, "/sys/sh/telnetd -p  2323") == 0);
    assert(o.info.started == 1765000000 && o.info.restarts == 3 && o.info.last_exit == 143);
    assert(o.info.boot && o.info.pid == 0);

    r.info = (service_info){ .name = "x", .command = "/x", .state = SERVICE_RUNNING, .pid = 41,
                             .last_exit = -1 };
    n = service_format_reply(&r, buf, sizeof buf);
    assert(service_parse_reply(buf, (size_t)n, &o) == 0);
    assert(o.info.pid == 41 && o.info.last_exit == -1 && !o.info.boot && o.info.started == 0);
}

static void test_bad_replies(void)
{
    service_reply o;
    // An unknown errno name is EIO.
    assert(service_parse_reply("err EWHATEVER", 13, &o) == 0);
    assert(o.kind == SERVICE_REPLY_ERR && o.err == EIO);
    const char *bad[] = {
        "", "okay", "err", "err ENOENT x", "nope end",
        "ok telnetd running 1 2 3 4",                        // truncated: no boot, no command
        "ok telnetd running 1 2 3 4 1",                      // no command
        "ok telnetd sleeping 1 2 3 4 1 /x",                  // unknown state
        "ok tel.netd running 1 2 3 4 1 /x",                  // bad name
        "ok telnetd running x 2 3 4 1 /x",                   // not a number
        "ok telnetd running 1 2 3 4 2 /x",                   // boot not 0/1
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        errno = 0;
        int r = service_parse_reply(bad[i], strlen(bad[i]), &o);
        if (r != -1 || errno != EINVAL) {
            fprintf(stderr, "accepted: '%s'\n", bad[i]);
            assert(0);
        }
    }
    // A truncated message (the length cuts the command off) still parses its fields.
    const char *full = "ok a running 1 2 3 4 1 /sys/sh/a";
    assert(service_parse_reply(full, strlen(full) - 9, &o) == -1);   // cut before the command
}

static void test_names(void)
{
    assert(strcmp(service_state_name(SERVICE_FAILED), "failed") == 0);
    assert(strcmp(service_state_name((service_state)9), "unknown") == 0);
    assert(strcmp(service_errno_name(EALREADY), "EALREADY") == 0);
    assert(strcmp(service_errno_name(12345), "EIO") == 0);
    assert(service_errno_from_name("ETIMEDOUT") == ETIMEDOUT);
}

int main(void)
{
    test_requests_round_trip();
    test_bad_requests();
    test_replies_round_trip();
    test_bad_replies();
    test_names();
    puts("test_service_proto: all passed");
    return 0;
}
