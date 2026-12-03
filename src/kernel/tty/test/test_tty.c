// Host unit tests for the TTY's line discipline, input queue and escaping.
// Run with `make test` in src/.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "tty_escape.h"
#include "tty_ldisc.h"
#include "tty_queue.h"

// A fake TTY: echo goes to a string, delivered input to a real queue.
static char echoed[4096];
static size_t echoed_len;
static tty_queue_t queue;
static tty_ldisc_t ld;

static void fake_echo(void *ctx, const char *text, size_t len)
{
    (void)ctx;
    memcpy(echoed + echoed_len, text, len);
    echoed_len += len;
    echoed[echoed_len] = '\0';
}

static bool fake_deliver(void *ctx, const char *bytes, size_t len)
{
    (void)ctx;
    return tty_queue_put(&queue, bytes, len);
}

static void setup(void)
{
    echoed_len = 0;
    echoed[0] = '\0';
    tty_queue_init(&queue);
    const tty_ldisc_ops_t ops = { fake_echo, fake_deliver, NULL };
    tty_ldisc_init(&ld, &ops);
}

static void type(const char *keys)
{
    for (; *keys; keys++)
        tty_ldisc_input(&ld, *keys);
}

// Everything readers would get, as a string (whole queue, no line stops).
static const char *queued(void)
{
    static char buf[TTY_QUEUE_SIZE + 1];
    size_t n = tty_queue_get(&queue, buf, sizeof buf - 1, false);
    buf[n] = '\0';
    return buf;
}

#define CHECK_STR(actual, expected) do {                                     \
        const char *a_ = (actual), *e_ = (expected);                         \
        if (strcmp(a_, e_) != 0) {                                           \
            fprintf(stderr, "%s:%d: got \"%s\", expected \"%s\"\n",          \
                    __FILE__, __LINE__, a_, e_);                             \
            assert(0);                                                       \
        }                                                                    \
    } while (0)

static void test_line_is_held_until_enter(void)
{
    setup();
    type("ls");
    assert(tty_queue_count(&queue) == 0);
    type("\r");
    CHECK_STR(queued(), "ls\n");
    CHECK_STR(echoed, "ls\r\n");
}

static void test_cr_and_lf_both_end_a_line(void)
{
    setup();
    type("a\rb\n");
    CHECK_STR(queued(), "a\nb\n");
}

static void test_backspace_and_delete_erase(void)
{
    setup();
    type("abc\x7f\bx\r");
    CHECK_STR(queued(), "ax\n");
    CHECK_STR(echoed, "abc\b \b\b \bx\r\n");
}

static void test_backspace_on_empty_line_does_nothing(void)
{
    setup();
    type("\x7f\r");
    CHECK_STR(queued(), "\n");
    CHECK_STR(echoed, "\r\n");
}

static void test_ctrl_u_kills_the_line(void)
{
    setup();
    type("abc\x15z\r");
    CHECK_STR(queued(), "z\n");
}

static void test_escape_sequences_are_dropped(void)
{
    setup();
    // Up arrow, F1 (ESC O P), Page Up (ESC [ 5 ~), Alt+x.
    type("a\x1b[A\x1bOP\x1b[5~\x1bxb\r");
    CHECK_STR(queued(), "ab\n");
    CHECK_STR(echoed, "ab\r\n");
}

static void test_control_chars_and_non_ascii_are_ignored(void)
{
    setup();
    type("a\x01\x03\xc3\xa9\tb\r");
    CHECK_STR(queued(), "a\tb\n");
}

static void test_full_line_rings_the_bell(void)
{
    setup();
    for (int i = 0; i < TTY_LINE_MAX; i++)
        type("x");
    echoed_len = 0;
    type("y");
    CHECK_STR(echoed, "\a");
    type("\r");
    assert(tty_queue_count(&queue) == TTY_LINE_MAX + 1);
}

static void test_no_echo_still_edits(void)
{
    setup();
    tty_ldisc_set_mode(&ld, true, false);
    type("ab\x7f\r");
    CHECK_STR(queued(), "a\n");
    CHECK_STR(echoed, "");
}

static void test_raw_mode_passes_everything(void)
{
    setup();
    tty_ldisc_set_mode(&ld, false, true);
    type("a\x7f\x1b[A\r");
    CHECK_STR(queued(), "a\x7f\x1b[A\r");
    CHECK_STR(echoed, "a\x7f\x1b[A\r");
}

static void test_leaving_canonical_delivers_partial_line(void)
{
    setup();
    type("ab");
    tty_ldisc_set_mode(&ld, false, false);
    CHECK_STR(queued(), "ab");
}

static void test_full_queue_drops_line_and_rings(void)
{
    setup();
    char filler[TTY_QUEUE_SIZE - 2];
    memset(filler, 'f', sizeof filler);
    assert(tty_queue_put(&queue, filler, sizeof filler));
    type("abc");
    echoed_len = 0;
    type("\r");   // "abc\n" needs 4 bytes, 2 are free
    CHECK_STR(echoed, "\r\n\a");
    assert(tty_queue_count(&queue) == sizeof filler);
}

static void test_queue_get_stops_after_newline(void)
{
    setup();
    tty_queue_put(&queue, "one\ntwo\n", 8);
    char buf[16];
    assert(tty_queue_get(&queue, buf, sizeof buf, true) == 4);
    assert(memcmp(buf, "one\n", 4) == 0);
    assert(tty_queue_get(&queue, buf, sizeof buf, true) == 4);
    assert(memcmp(buf, "two\n", 4) == 0);
    assert(tty_queue_get(&queue, buf, sizeof buf, true) == 0);
}

static void test_queue_long_line_over_several_reads(void)
{
    setup();
    tty_queue_put(&queue, "abcde\n", 6);
    char buf[4];
    assert(tty_queue_get(&queue, buf, 4, true) == 4);
    assert(memcmp(buf, "abcd", 4) == 0);
    assert(tty_queue_get(&queue, buf, 4, true) == 2);
    assert(memcmp(buf, "e\n", 2) == 0);
}

static void test_queue_wraps_around(void)
{
    setup();
    char buf[TTY_QUEUE_SIZE];
    memset(buf, 'x', sizeof buf);
    assert(tty_queue_put(&queue, buf, TTY_QUEUE_SIZE - 3));
    assert(tty_queue_get(&queue, buf, TTY_QUEUE_SIZE - 3, false) == TTY_QUEUE_SIZE - 3);
    assert(tty_queue_put(&queue, "hello\n", 6));   // crosses the end
    assert(tty_queue_get(&queue, buf, sizeof buf, true) == 6);
    assert(memcmp(buf, "hello\n", 6) == 0);
}

static void test_queue_put_is_all_or_nothing(void)
{
    setup();
    char buf[TTY_QUEUE_SIZE];
    memset(buf, 'x', sizeof buf);
    assert(tty_queue_put(&queue, buf, TTY_QUEUE_SIZE));
    assert(!tty_queue_put(&queue, "a", 1));
    assert(tty_queue_count(&queue) == TTY_QUEUE_SIZE);
}

static void test_escape_shows_control_bytes(void)
{
    char out[64];
    const char in[] = "\x1b[2J\r\n\t\a\b\"q\"\\ \x7f\xc3";
    assert(tty_escape(out, sizeof out, in, sizeof in - 1) == sizeof in - 1);
    CHECK_STR(out, "\\x1b[2J\\r\\n\\t\\a\\b\\\"q\\\"\\\\ \\x7f\\xc3");
}

static void test_escape_keeps_nul_bytes(void)
{
    char out[16];
    assert(tty_escape(out, sizeof out, "a\0b", 3) == 3);
    CHECK_STR(out, "a\\x00b");
}

static void test_escape_stops_before_a_byte_that_does_not_fit(void)
{
    char out[6];   // room for 5 characters
    assert(tty_escape(out, sizeof out, "ab\x1b", 3) == 2);   // "\x1b" needs 4
    CHECK_STR(out, "ab");
    assert(tty_escape(out, sizeof out, "\x1b", 1) == 1);
    CHECK_STR(out, "\\x1b");
}

int main(void)
{
    test_line_is_held_until_enter();
    test_cr_and_lf_both_end_a_line();
    test_backspace_and_delete_erase();
    test_backspace_on_empty_line_does_nothing();
    test_ctrl_u_kills_the_line();
    test_escape_sequences_are_dropped();
    test_control_chars_and_non_ascii_are_ignored();
    test_full_line_rings_the_bell();
    test_no_echo_still_edits();
    test_raw_mode_passes_everything();
    test_leaving_canonical_delivers_partial_line();
    test_full_queue_drops_line_and_rings();
    test_queue_get_stops_after_newline();
    test_queue_long_line_over_several_reads();
    test_queue_wraps_around();
    test_queue_put_is_all_or_nothing();
    test_escape_shows_control_bytes();
    test_escape_keeps_nul_bytes();
    test_escape_stops_before_a_byte_that_does_not_fit();
    printf("tty: all tests passed\n");
    return 0;
}
