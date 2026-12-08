// Host unit tests for a pty's output ring. Run with `make test` in kernel/.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "pty_ring.h"

static char data[8];
static pty_ring_t ring;

static void setup(void)
{
    pty_ring_init(&ring, data, sizeof data);
}

static void test_starts_empty(void)
{
    setup();
    char buf[4];
    assert(pty_ring_count(&ring) == 0);
    assert(pty_ring_free(&ring) == 8);
    assert(pty_ring_get(&ring, buf, sizeof buf) == 0);
}

static void test_put_then_get_in_order(void)
{
    setup();
    char buf[8];
    assert(pty_ring_put(&ring, "abc", 3) == 3);
    assert(pty_ring_count(&ring) == 3);
    assert(pty_ring_free(&ring) == 5);
    assert(pty_ring_get(&ring, buf, sizeof buf) == 3);
    assert(memcmp(buf, "abc", 3) == 0);
    assert(pty_ring_count(&ring) == 0);
}

static void test_get_takes_at_most_len(void)
{
    setup();
    char buf[8];
    pty_ring_put(&ring, "abcdef", 6);
    assert(pty_ring_get(&ring, buf, 2) == 2);
    assert(memcmp(buf, "ab", 2) == 0);
    assert(pty_ring_get(&ring, buf, 8) == 4);
    assert(memcmp(buf, "cdef", 4) == 0);
}

static void test_full_takes_part_then_nothing(void)
{
    setup();
    assert(pty_ring_put(&ring, "0123456789", 10) == 8);
    assert(pty_ring_free(&ring) == 0);
    assert(pty_ring_put(&ring, "x", 1) == 0);
    char buf[8];
    assert(pty_ring_get(&ring, buf, 8) == 8);
    assert(memcmp(buf, "01234567", 8) == 0);
}

static void test_wraps_around(void)
{
    setup();
    char buf[8];
    pty_ring_put(&ring, "abcdef", 6);
    pty_ring_get(&ring, buf, 5);              // head at 5, one byte left
    assert(pty_ring_put(&ring, "ghijklm", 7) == 7);   // wraps past the end
    assert(pty_ring_free(&ring) == 0);
    assert(pty_ring_get(&ring, buf, 8) == 8);
    assert(memcmp(buf, "fghijklm", 8) == 0);
}

int main(void)
{
    test_starts_empty();
    test_put_then_get_in_order();
    test_get_takes_at_most_len();
    test_full_takes_part_then_nothing();
    test_wraps_around();
    printf("test_pty_ring: all passed\n");
    return 0;
}
