// Host unit tests for a pipe's buffer and end-of-file / broken-pipe rules.
// Run with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>

#include "pipe_buf.h"

#define SIZE 1024

static char data[SIZE];
static pipe_buf_t p;

static void setup(void)
{
    pipe_buf_init(&p, data, SIZE);
}

static void test_write_then_read(void)
{
    setup();
    assert(pipe_buf_write(&p, "hello", 5) == 5);
    char buf[16];
    assert(pipe_buf_read(&p, buf, 2) == 2 && memcmp(buf, "he", 2) == 0);
    assert(pipe_buf_read(&p, buf, sizeof buf) == 3 && memcmp(buf, "llo", 3) == 0);
}

static void test_empty_waits_then_eof(void)
{
    setup();
    char buf[4];
    assert(pipe_buf_read(&p, buf, sizeof buf) == -EAGAIN);
    assert(pipe_buf_write(&p, "ab", 2) == 2);
    p.writer_open = false;
    // What was written before the close is still read, then end of file.
    assert(pipe_buf_read(&p, buf, sizeof buf) == 2);
    assert(pipe_buf_read(&p, buf, sizeof buf) == 0);
}

static void test_zero_length(void)
{
    setup();
    char buf[1];
    assert(pipe_buf_read(&p, buf, 0) == 0);
    assert(pipe_buf_write(&p, buf, 0) == 0);
    p.reader_open = false;
    assert(pipe_buf_write(&p, buf, 0) == 0);
}

static void test_broken_pipe(void)
{
    setup();
    p.reader_open = false;
    assert(pipe_buf_write(&p, "x", 1) == -EPIPE);
}

static void test_full(void)
{
    setup();
    static char big[SIZE + 100];
    memset(big, 'a', sizeof big);
    // A long write takes what fits.
    assert(pipe_buf_write(&p, big, sizeof big) == SIZE);
    assert(pipe_buf_write(&p, "x", 1) == -EAGAIN);
    char buf[10];
    assert(pipe_buf_read(&p, buf, sizeof buf) == 10);
    // A full pipe with its reader gone is broken, not just full.
    p.reader_open = false;
    assert(pipe_buf_write(&p, "x", 1) == -EPIPE);
}

static void test_short_writes_are_whole(void)
{
    setup();
    static char fill[SIZE - 100];
    assert(pipe_buf_write(&p, fill, sizeof fill) == (ssize_t)sizeof fill);
    // 100 bytes of room: a 200-byte write (short) waits rather than split...
    static char line[PIPE_BUF_ATOMIC];
    assert(pipe_buf_write(&p, line, 200) == -EAGAIN);
    assert(p.count == sizeof fill);
    // ...a long one is split.
    static char lng[PIPE_BUF_ATOMIC + 1];
    assert(pipe_buf_write(&p, lng, sizeof lng) == 100);
}

static void test_wraps_around(void)
{
    setup();
    static char in[SIZE], out[SIZE];
    for (int round = 0; round < 5; round++) {
        // 700-byte chunks drift across the buffer's end.
        for (size_t i = 0; i < 700; i++)
            in[i] = (char)(round * 31 + i);
        size_t put = 0;
        while (put < 700)
            put += (size_t)pipe_buf_write(&p, in + put, 700 - put);
        assert(pipe_buf_read(&p, out, SIZE) == 700);
        assert(memcmp(in, out, 700) == 0);
    }
    assert(p.head != 0);   // the test did wrap
}

// poll(): the read end is ready with data, hangs up once the writer is
// gone; the write end is ready with PIPE_BUF_ATOMIC bytes of room, and
// with an error once the reader is gone.
static void test_poll(void)
{
    setup();
    assert(pipe_buf_poll(&p, true) == 0);
    assert(pipe_buf_poll(&p, false) == POLLOUT);
    assert(pipe_buf_write(&p, "x", 1) == 1);
    assert(pipe_buf_poll(&p, true) == POLLIN);
    p.writer_open = false;
    assert(pipe_buf_poll(&p, true) == (POLLIN | POLLHUP));
    char buf[4];
    assert(pipe_buf_read(&p, buf, sizeof buf) == 1);
    assert(pipe_buf_poll(&p, true) == POLLHUP);

    setup();
    char block[SIZE];
    memset(block, 'a', sizeof block);
    assert(pipe_buf_write(&p, block, SIZE - PIPE_BUF_ATOMIC) == SIZE - PIPE_BUF_ATOMIC);
    assert(pipe_buf_poll(&p, false) == POLLOUT);   // exactly PIPE_BUF_ATOMIC left
    assert(pipe_buf_write(&p, block, 1) == 1);
    assert(pipe_buf_poll(&p, false) == 0);
    p.reader_open = false;
    assert(pipe_buf_poll(&p, false) == (POLLOUT | POLLERR));
}

int main(void)
{
    test_write_then_read();
    test_empty_waits_then_eof();
    test_zero_length();
    test_broken_pipe();
    test_full();
    test_short_writes_are_whole();
    test_wraps_around();
    test_poll();
    printf("test_pipe_buf: all tests passed\n");
    return 0;
}
