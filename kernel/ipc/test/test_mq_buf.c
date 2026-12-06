// Host unit tests for a message queue's messages and its name and size
// rules. Run with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "ipc.h"
#include "mq_buf.h"

#define MAXMSG 3
#define MSGSIZE 8

static char data[MAXMSG * (2 + MSGSIZE)];
static mq_buf_t b;

static void setup(void)
{
    assert(mq_buf_bytes(MAXMSG, MSGSIZE) == sizeof data);
    mq_buf_init(&b, data, MAXMSG, MSGSIZE);
}

static void test_messages_keep_their_bounds_and_order(void)
{
    setup();
    assert(mq_buf_put(&b, "one", 3) == 0);
    assert(mq_buf_put(&b, "second", 6) == 0);
    char buf[MSGSIZE];
    assert(mq_buf_take(&b, buf, sizeof buf) == 3 && memcmp(buf, "one", 3) == 0);
    assert(mq_buf_take(&b, buf, sizeof buf) == 6 && memcmp(buf, "second", 6) == 0);
    assert(mq_buf_take(&b, buf, sizeof buf) == -EAGAIN);
}

static void test_empty_message(void)
{
    setup();
    assert(mq_buf_put(&b, NULL, 0) == 0);
    char buf[MSGSIZE];
    assert(mq_buf_take(&b, buf, sizeof buf) == 0);
    assert(b.count == 0);
}

static void test_full_queue_refuses_until_one_is_taken(void)
{
    setup();
    for (int i = 0; i < MAXMSG; i++)
        assert(mq_buf_put(&b, "x", 1) == 0);
    assert(mq_buf_put(&b, "y", 1) == -EAGAIN);
    char buf[MSGSIZE];
    assert(mq_buf_take(&b, buf, sizeof buf) == 1);
    assert(mq_buf_put(&b, "y", 1) == 0);
}

static void test_wraps_around(void)
{
    setup();
    char buf[MSGSIZE];
    for (int i = 0; i < 10; i++) {
        char msg[2] = { (char)('a' + i), 0 };
        assert(mq_buf_put(&b, msg, 1) == 0);
        assert(mq_buf_put(&b, msg, 2) == 0);
        assert(mq_buf_take(&b, buf, sizeof buf) == 1 && buf[0] == msg[0]);
        assert(mq_buf_take(&b, buf, sizeof buf) == 2 && buf[0] == msg[0]);
    }
}

static void test_message_too_big(void)
{
    setup();
    char big[MSGSIZE + 1] = { 0 };
    assert(mq_buf_put(&b, big, MSGSIZE + 1) == -EMSGSIZE);
    assert(mq_buf_put(&b, big, MSGSIZE) == 0);
}

// POSIX: the buffer must fit the largest message, even when the one
// waiting is short; the message stays for a bigger buffer.
static void test_small_buffer_is_refused(void)
{
    setup();
    assert(mq_buf_put(&b, "hi", 2) == 0);
    char buf[MSGSIZE];
    assert(mq_buf_take(&b, buf, MSGSIZE - 1) == -EMSGSIZE);
    assert(mq_buf_take(&b, buf, MSGSIZE) == 2);
}

static void test_names(void)
{
    assert(mq_check_name("/jobs") == 0);
    assert(mq_check_name("/a") == 0);
    assert(mq_check_name("/wm.client-1") == 0);
    assert(mq_check_name(NULL) == -EINVAL);
    assert(mq_check_name("") == -EINVAL);
    assert(mq_check_name("/") == -EINVAL);
    assert(mq_check_name("jobs") == -EINVAL);
    assert(mq_check_name("/a/b") == -EINVAL);
    assert(mq_check_name("/.") == -EINVAL);
    assert(mq_check_name("/..") == -EINVAL);
    assert(mq_check_name("/...") == 0);
    char name[IPC_MQ_NAME_MAX + 3];
    name[0] = '/';
    memset(name + 1, 'n', IPC_MQ_NAME_MAX);
    name[IPC_MQ_NAME_MAX + 1] = '\0';
    assert(mq_check_name(name) == 0);
    strcat(name, "n");
    assert(mq_check_name(name) == -ENAMETOOLONG);
}

static void test_sizes(void)
{
    assert(mq_check_sizes(1, 1) == 0);
    assert(mq_check_sizes(IPC_MQ_MAXMSG_MAX, IPC_MQ_MSGSIZE_MAX) == 0);
    assert(mq_check_sizes(0, 10) == -EINVAL);
    assert(mq_check_sizes(10, 0) == -EINVAL);
    assert(mq_check_sizes(-1, 10) == -EINVAL);
    assert(mq_check_sizes(IPC_MQ_MAXMSG_MAX + 1, 10) == -EINVAL);
    assert(mq_check_sizes(10, IPC_MQ_MSGSIZE_MAX + 1) == -EINVAL);
}

int main(void)
{
    test_messages_keep_their_bounds_and_order();
    test_empty_message();
    test_full_queue_refuses_until_one_is_taken();
    test_wraps_around();
    test_message_too_big();
    test_small_buffer_is_refused();
    test_names();
    test_sizes();
    printf("test_mq_buf: all tests passed\n");
    return 0;
}
