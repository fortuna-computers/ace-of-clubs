// Host unit tests for the TTY's line discipline, input queue and escaping.
// Run with `make test` in kernel/.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "tty_escape.h"
#include "tty_ldisc.h"
#include "tty_queue.h"
#include "tty_report.h"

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

static bool fake_deliver(void *ctx, const char *bytes, size_t len, bool end_of_file)
{
    (void)ctx;
    return tty_queue_put(&queue, bytes, len, end_of_file);
}

static int interrupts;

static void fake_interrupt(void *ctx)
{
    (void)ctx;
    interrupts++;
}

static void setup(void)
{
    echoed_len = 0;
    echoed[0] = '\0';
    interrupts = 0;
    tty_queue_init(&queue);
    const tty_ldisc_ops_t ops = { fake_echo, fake_deliver, fake_interrupt, NULL };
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
    bool eof;
    size_t n = tty_queue_get(&queue, buf, sizeof buf - 1, false, &eof);
    buf[n] = '\0';
    return buf;
}

// One canonical read of up to len bytes, as a string; "<EOF>" for end of file.
static const char *read_line(size_t len)
{
    static char buf[TTY_QUEUE_SIZE + 1];
    bool eof;
    size_t n = tty_queue_get(&queue, buf, len, true, &eof);
    if (eof) {
        assert(n == 0);
        return "<EOF>";
    }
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

static void test_control_chars_are_ignored(void)
{
    setup();
    type("a\x01\x03\tb\r");
    CHECK_STR(queued(), "a\tb\n");
    assert(interrupts == 0);   // Ctrl-C is a plain byte until interrupts are on
}

static void test_utf8_is_accepted_and_echoed_whole(void)
{
    setup();
    type("caf\xc3\xa9 \xe2\x82\xac\r");
    CHECK_STR(queued(), "caf\xc3\xa9 \xe2\x82\xac\n");
    CHECK_STR(echoed, "caf\xc3\xa9 \xe2\x82\xac\r\n");
}

static void test_invalid_utf8_is_dropped(void)
{
    setup();
    // stray continuation, a cut-off character, an overlong '/'
    type("a\x80" "b\xc3" "c\xe0\x80\xaf" "d\r");
    CHECK_STR(queued(), "abcd\n");
}

static void test_backspace_erases_a_whole_character(void)
{
    setup();
    type("a\xf0\x9f\x82\xa1\x7f\xc3\xa9\x7f\x7f\r");
    CHECK_STR(queued(), "\n");
    CHECK_STR(echoed, "a\xf0\x9f\x82\xa1\b \b\xc3\xa9\b \b\b \b\r\n");
}

static void test_character_that_does_not_fit_rings(void)
{
    setup();
    for (int i = 0; i < TTY_LINE_MAX - 1; i++)
        type("x");
    echoed_len = 0;
    type("\xc3\xa9");   // two bytes, one left
    CHECK_STR(echoed, "\a");
    type("y\r");
    assert(tty_queue_count(&queue) == TTY_LINE_MAX + 1);
}

static void test_ctrl_c_interrupts_and_drops_the_line(void)
{
    setup();
    tty_ldisc_set_interrupt(&ld, true);
    type("abc\x03");
    assert(interrupts == 1);
    CHECK_STR(echoed, "abc^C\r\n");
    type("d\r");
    CHECK_STR(queued(), "d\n");
}

static void test_ctrl_c_interrupts_in_raw_mode_without_echo(void)
{
    setup();
    tty_ldisc_set_mode(&ld, false, false);
    tty_ldisc_set_interrupt(&ld, true);
    type("a\x03" "b");
    assert(interrupts == 1);
    CHECK_STR(queued(), "ab");
    CHECK_STR(echoed, "^C\r\n");
}

static void test_ctrl_c_is_a_byte_in_raw_mode_when_off(void)
{
    setup();
    tty_ldisc_set_mode(&ld, false, false);
    type("a\x03");
    assert(interrupts == 0);
    CHECK_STR(queued(), "a\x03");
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

static void test_raw_mode_crnl_turns_enter_into_newline(void)
{
    setup();
    tty_ldisc_set_mode(&ld, false, true);
    tty_ldisc_set_crnl(&ld, true);
    type("a\rb\n");
    CHECK_STR(queued(), "a\nb\n");
    CHECK_STR(echoed, "a\r\nb\n");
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
    assert(tty_queue_put(&queue, filler, sizeof filler, false));
    type("abc");
    echoed_len = 0;
    type("\r");   // "abc\n" needs 4 bytes, 2 are free
    CHECK_STR(echoed, "\r\n\a");
    assert(tty_queue_count(&queue) == sizeof filler);
}

static void test_queue_get_stops_after_newline(void)
{
    setup();
    bool eof;
    tty_queue_put(&queue, "one\ntwo\n", 8, false);
    char buf[16];
    assert(tty_queue_get(&queue, buf, sizeof buf, true, &eof) == 4);
    assert(memcmp(buf, "one\n", 4) == 0);
    assert(tty_queue_get(&queue, buf, sizeof buf, true, &eof) == 4);
    assert(memcmp(buf, "two\n", 4) == 0);
    assert(tty_queue_get(&queue, buf, sizeof buf, true, &eof) == 0);
}

static void test_queue_long_line_over_several_reads(void)
{
    setup();
    bool eof;
    tty_queue_put(&queue, "abcde\n", 6, false);
    char buf[4];
    assert(tty_queue_get(&queue, buf, 4, true, &eof) == 4);
    assert(memcmp(buf, "abcd", 4) == 0);
    assert(tty_queue_get(&queue, buf, 4, true, &eof) == 2);
    assert(memcmp(buf, "e\n", 2) == 0);
}

static void test_queue_wraps_around(void)
{
    setup();
    bool eof;
    char buf[TTY_QUEUE_SIZE];
    memset(buf, 'x', sizeof buf);
    assert(tty_queue_put(&queue, buf, TTY_QUEUE_SIZE - 3, false));
    assert(tty_queue_get(&queue, buf, TTY_QUEUE_SIZE - 3, false, &eof) == TTY_QUEUE_SIZE - 3);
    assert(tty_queue_put(&queue, "hello\n", 6, false));   // crosses the end
    assert(tty_queue_get(&queue, buf, sizeof buf, true, &eof) == 6);
    assert(memcmp(buf, "hello\n", 6) == 0);
}

static void test_queue_put_is_all_or_nothing(void)
{
    setup();
    char buf[TTY_QUEUE_SIZE];
    memset(buf, 'x', sizeof buf);
    assert(tty_queue_put(&queue, buf, TTY_QUEUE_SIZE, false));
    assert(!tty_queue_put(&queue, "a", 1, false));
    assert(tty_queue_count(&queue) == TTY_QUEUE_SIZE);
}

static void test_ctrl_d_on_empty_line_is_end_of_file(void)
{
    setup();
    type("\x04");
    CHECK_STR(echoed, "");   // nothing is echoed
    CHECK_STR(read_line(16), "<EOF>");
    assert(tty_queue_count(&queue) == 0);   // once per Ctrl-D
}

static void test_ctrl_d_after_text_sends_it_without_newline(void)
{
    setup();
    type("ab\x04");
    CHECK_STR(echoed, "ab");
    CHECK_STR(read_line(16), "ab");
    assert(tty_queue_count(&queue) == 0);   // the mark went with the text
    type("\x04");   // the second Ctrl-D, now on an empty line
    CHECK_STR(read_line(16), "<EOF>");
}

static void test_ctrl_d_after_a_line_is_its_own_end_of_file(void)
{
    setup();
    type("one\r\x04two\r");
    CHECK_STR(read_line(16), "one\n");
    CHECK_STR(read_line(16), "<EOF>");
    CHECK_STR(read_line(16), "two\n");   // reading goes on after end of file
}

static void test_ctrl_d_text_that_exactly_fills_the_read(void)
{
    setup();
    type("abc\x04");
    CHECK_STR(read_line(3), "abc");
    assert(tty_queue_count(&queue) == 0);   // not a second, false end of file
}

static void test_ctrl_d_text_over_several_reads(void)
{
    setup();
    type("abcde\x04");
    CHECK_STR(read_line(2), "ab");
    CHECK_STR(read_line(2), "cd");
    CHECK_STR(read_line(2), "e");
    assert(tty_queue_count(&queue) == 0);
}

static void test_ctrl_d_ends_a_utf8_character_cut_short(void)
{
    setup();
    type("a\xc3\x04");   // first byte of "é", then Ctrl-D
    CHECK_STR(read_line(16), "a");
}

static void test_ctrl_d_is_a_byte_in_raw_mode(void)
{
    setup();
    tty_ldisc_set_mode(&ld, false, false);
    type("\x04");
    CHECK_STR(queued(), "\x04");
}

static void test_ctrl_d_with_a_full_queue_rings(void)
{
    setup();
    char filler[TTY_QUEUE_SIZE - 2];
    memset(filler, 'f', sizeof filler);
    assert(tty_queue_put(&queue, filler, sizeof filler, false));
    type("ab");
    echoed_len = 0;
    type("\x04");   // "ab" plus the mark needs 3 slots, 2 are free
    CHECK_STR(echoed, "\a");
    assert(tty_queue_count(&queue) == sizeof filler);
}

static void test_ctrl_c_drops_a_pending_end_of_file(void)
{
    setup();
    tty_ldisc_set_interrupt(&ld, true);
    type("\x04");
    tty_queue_init(&queue);   // what tty.c does on Ctrl-C
    type("x\r");
    CHECK_STR(read_line(16), "x\n");
}

static void test_queue_mark_wraps_around(void)
{
    setup();
    bool eof;
    char buf[TTY_QUEUE_SIZE];
    memset(buf, 'x', sizeof buf);
    assert(tty_queue_put(&queue, buf, TTY_QUEUE_SIZE - 2, false));
    assert(tty_queue_get(&queue, buf, TTY_QUEUE_SIZE - 2, false, &eof) == TTY_QUEUE_SIZE - 2);
    assert(tty_queue_put(&queue, "ab", 2, true));   // the mark lands at index 0
    CHECK_STR(read_line(16), "ab");
    assert(tty_queue_put(&queue, "c\n", 2, false));   // reuses the mark's slot
    CHECK_STR(read_line(16), "c\n");
    assert(tty_queue_count(&queue) == 0);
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

static size_t size_of(const char *bytes, unsigned *rows, unsigned *cols)
{
    *rows = *cols = 0;
    return tty_report_size(bytes, strlen(bytes), rows, cols);
}

static void test_size_report_is_parsed(void)
{
    unsigned r, c;
    assert(size_of("\x1b[8;32;87t", &r, &c) == 10);
    assert(r == 32 && c == 87);
    assert(size_of("\x1b[8;24;80tls\r", &r, &c) == 10);   // typed bytes after it
    assert(r == 24 && c == 80);
}

static void test_size_report_needs_the_whole_form(void)
{
    unsigned r, c;
    assert(size_of("\x1b[8;32;87", &r, &c) == 0);    // cut short
    assert(size_of("\x1b[8;32t", &r, &c) == 0);      // one number
    assert(size_of("\x1b[4;32;87t", &r, &c) == 0);   // pixel size report
    assert(size_of("\x1b[A", &r, &c) == 0);          // a key
    assert(size_of("\x1b[8;;87t", &r, &c) == 0);
    assert(size_of("\x1b[8;123456;87t", &r, &c) == 0);
    assert(size_of("x\x1b[8;32;87t", &r, &c) == 0);  // only at the start
    assert(r == 0 && c == 0);
}

static void test_size_report_of_zero_is_skipped_but_unused(void)
{
    unsigned r, c;
    assert(size_of("\x1b[8;0;80t", &r, &c) == 9);
    assert(r == 0 && c == 0);
}

static bool incomplete(const char *bytes)
{
    return tty_report_incomplete(bytes, strlen(bytes));
}

static void test_incomplete_escape_sequences(void)
{
    assert(!incomplete(""));
    assert(!incomplete("abc"));
    assert(incomplete("\x1b"));
    assert(incomplete("ab\x1b["));
    assert(incomplete("\x1b[8;32;8"));
    assert(incomplete("\x1bO"));
    assert(!incomplete("\x1b[8;32;87t"));
    assert(!incomplete("\x1b[A"));
    assert(!incomplete("\x1bOP"));      // F1
    assert(!incomplete("\x1bx"));       // Alt+x
    assert(!incomplete("\x1b[Ax"));
    assert(incomplete("\x1b[A\x1b["));  // the last one counts
}

int main(void)
{
    test_line_is_held_until_enter();
    test_cr_and_lf_both_end_a_line();
    test_backspace_and_delete_erase();
    test_backspace_on_empty_line_does_nothing();
    test_ctrl_u_kills_the_line();
    test_escape_sequences_are_dropped();
    test_control_chars_are_ignored();
    test_utf8_is_accepted_and_echoed_whole();
    test_invalid_utf8_is_dropped();
    test_backspace_erases_a_whole_character();
    test_character_that_does_not_fit_rings();
    test_ctrl_c_interrupts_and_drops_the_line();
    test_ctrl_c_interrupts_in_raw_mode_without_echo();
    test_ctrl_c_is_a_byte_in_raw_mode_when_off();
    test_full_line_rings_the_bell();
    test_no_echo_still_edits();
    test_raw_mode_passes_everything();
    test_raw_mode_crnl_turns_enter_into_newline();
    test_leaving_canonical_delivers_partial_line();
    test_full_queue_drops_line_and_rings();
    test_queue_get_stops_after_newline();
    test_queue_long_line_over_several_reads();
    test_queue_wraps_around();
    test_queue_put_is_all_or_nothing();
    test_ctrl_d_on_empty_line_is_end_of_file();
    test_ctrl_d_after_text_sends_it_without_newline();
    test_ctrl_d_after_a_line_is_its_own_end_of_file();
    test_ctrl_d_text_that_exactly_fills_the_read();
    test_ctrl_d_text_over_several_reads();
    test_ctrl_d_ends_a_utf8_character_cut_short();
    test_ctrl_d_is_a_byte_in_raw_mode();
    test_ctrl_d_with_a_full_queue_rings();
    test_ctrl_c_drops_a_pending_end_of_file();
    test_queue_mark_wraps_around();
    test_escape_shows_control_bytes();
    test_escape_keeps_nul_bytes();
    test_escape_stops_before_a_byte_that_does_not_fit();
    test_size_report_is_parsed();
    test_size_report_needs_the_whole_form();
    test_size_report_of_zero_is_skipped_but_unused();
    test_incomplete_escape_sequences();
    printf("tty: all tests passed\n");
    return 0;
}
