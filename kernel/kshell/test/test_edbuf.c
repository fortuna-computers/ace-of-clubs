// Host unit tests for the text buffer behind kshell's `edit`.
// Run with `make test` in kernel/.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "kshell_edbuf.h"

static char storage[64];
static kshell_edbuf_t b;

// A buffer holding text, cursor at the top.
static void load(const char *text)
{
    size_t len = strlen(text);
    memcpy(storage, text, len);
    kshell_edbuf_init(&b, storage, sizeof storage, len);
}

// The buffer's text, '\0'-ended.
static const char *text(void)
{
    static char copy[sizeof storage + 1];
    memcpy(copy, b.text, b.len);
    copy[b.len] = '\0';
    return copy;
}

#define CHECK_TEXT(expected) do {                                            \
        if (strcmp(text(), (expected)) != 0) {                               \
            fprintf(stderr, "%s:%d: got \"%s\", expected \"%s\"\n",          \
                    __FILE__, __LINE__, text(), (expected));                 \
            assert(0);                                                       \
        }                                                                    \
    } while (0)

static void test_insert_and_backspace(void)
{
    load("");
    assert(!b.changed);
    assert(kshell_edbuf_insert(&b, "ab", 2));
    assert(kshell_edbuf_insert(&b, "\n", 1));
    assert(kshell_edbuf_insert(&b, "c", 1));
    CHECK_TEXT("ab\nc");
    assert(b.changed && b.cursor == 4);
    assert(kshell_edbuf_backspace(&b));
    assert(kshell_edbuf_backspace(&b));   // joins the lines
    CHECK_TEXT("ab");
    assert(kshell_edbuf_backspace(&b) && kshell_edbuf_backspace(&b));
    assert(!kshell_edbuf_backspace(&b));   // at the start
    CHECK_TEXT("");
}

static void test_insert_in_middle_and_delete(void)
{
    load("hello");
    kshell_edbuf_right(&b);
    kshell_edbuf_right(&b);
    assert(kshell_edbuf_insert(&b, "XY", 2));
    CHECK_TEXT("heXYllo");
    assert(b.cursor == 4);
    assert(kshell_edbuf_delete(&b));
    CHECK_TEXT("heXYlo");
    kshell_edbuf_end(&b);
    assert(!kshell_edbuf_delete(&b));   // at the end
}

static void test_insert_refused_when_full(void)
{
    load("");
    char big[sizeof storage];
    memset(big, 'x', sizeof big);
    assert(kshell_edbuf_insert(&b, big, sizeof big - 1));
    assert(kshell_edbuf_insert(&b, "y", 1));
    assert(!kshell_edbuf_insert(&b, "z", 1));
    assert(b.len == sizeof storage);
}

static void test_utf8_moves_and_deletes_whole_characters(void)
{
    load("a\xc3\xa9" "b");   // a é b
    kshell_edbuf_right(&b);
    kshell_edbuf_right(&b);
    assert(b.cursor == 3);   // past both bytes of é
    assert(kshell_edbuf_column(&b, b.cursor) == 2);
    kshell_edbuf_left(&b);
    assert(b.cursor == 1);
    assert(kshell_edbuf_delete(&b));
    CHECK_TEXT("ab");
    load("x\xe2\x82\xac");   // x €
    kshell_edbuf_end(&b);
    assert(kshell_edbuf_backspace(&b));
    CHECK_TEXT("x");
}

static void test_left_and_right_cross_lines(void)
{
    load("ab\ncd");
    kshell_edbuf_end(&b);
    kshell_edbuf_right(&b);
    assert(b.cursor == 3);   // start of "cd"
    kshell_edbuf_left(&b);
    assert(b.cursor == 2);
    load("ab");
    kshell_edbuf_left(&b);   // at the start: stays
    assert(b.cursor == 0);
}

static void test_up_and_down_keep_the_column(void)
{
    load("abcdef\nxy\nlonger line");
    kshell_edbuf_end(&b);          // column 6 on line 0
    kshell_edbuf_down(&b, 1);      // "xy" is short: its end
    assert(b.cursor == 9);
    kshell_edbuf_down(&b, 1);      // back to column 6
    assert(kshell_edbuf_column(&b, b.cursor) == 6);
    assert(kshell_edbuf_line_of(&b, b.cursor) == 2);
    kshell_edbuf_up(&b, 2);
    assert(b.cursor == 6);
}

static void test_up_on_first_line_and_down_on_last(void)
{
    load("abc\ndef");
    kshell_edbuf_right(&b);
    kshell_edbuf_up(&b, 1);
    assert(b.cursor == 0);
    kshell_edbuf_down(&b, 1);
    kshell_edbuf_down(&b, 1);      // last line: its end
    assert(b.cursor == 7);
}

static void test_page_moves_as_far_as_it_can(void)
{
    load("1\n2\n3\n4\n5");
    kshell_edbuf_down(&b, 10);
    assert(kshell_edbuf_line_of(&b, b.cursor) == 4);
    kshell_edbuf_up(&b, 2);
    assert(kshell_edbuf_line_of(&b, b.cursor) == 2);
}

static void test_lines_and_line_bounds(void)
{
    load("ab\n\ncd\n");
    assert(kshell_edbuf_lines(&b) == 4);   // the empty last line counts
    assert(kshell_edbuf_line_start(&b, 5) == 4);
    assert(kshell_edbuf_line_end(&b, 4) == 6);
    size_t next;
    assert(kshell_edbuf_next_line(&b, 0, &next) && next == 3);
    assert(kshell_edbuf_next_line(&b, 4, &next) && next == 7);
    assert(!kshell_edbuf_next_line(&b, 7, &next));
    size_t prev;
    assert(kshell_edbuf_prev_line(&b, 4, &prev) && prev == 3);
    assert(!kshell_edbuf_prev_line(&b, 0, &prev));
    load("");
    assert(kshell_edbuf_lines(&b) == 1);
}

static void test_tabs_take_cells_to_the_next_stop(void)
{
    load("a\tb");
    assert(kshell_edbuf_column(&b, 2) == 8);
    kshell_edbuf_end(&b);
    assert(kshell_edbuf_column(&b, b.cursor) == 9);
    load("a\tb\nxxxxx");
    kshell_edbuf_down(&b, 1);
    kshell_edbuf_end(&b);          // column 5, inside the tab above
    kshell_edbuf_up(&b, 1);
    assert(b.cursor == 1);         // on the tab
}

static void test_render_clips_and_expands(void)
{
    char out[64 * 4 + 1];
    load("a\tb\x01" "c\n");
    assert(kshell_edbuf_render(&b, 0, 0, 20, out) == 11);
    assert(strcmp(out, "a       b?c") == 0);
    kshell_edbuf_render(&b, 0, 3, 7, out);
    assert(strcmp(out, "     b?") == 0);
    kshell_edbuf_render(&b, 0, 0, 0, out);
    assert(strcmp(out, "") == 0);
    load("\xc3\xa9t\xc3\xa9");   // été
    kshell_edbuf_render(&b, 0, 1, 2, out);
    assert(strcmp(out, "t\xc3\xa9") == 0);
}

int main(void)
{
    test_insert_and_backspace();
    test_insert_in_middle_and_delete();
    test_insert_refused_when_full();
    test_utf8_moves_and_deletes_whole_characters();
    test_left_and_right_cross_lines();
    test_up_and_down_keep_the_column();
    test_up_on_first_line_and_down_on_last();
    test_page_moves_as_far_as_it_can();
    test_lines_and_line_bounds();
    test_tabs_take_cells_to_the_next_stop();
    test_render_clips_and_expands();
    puts("edbuf tests passed");
    return 0;
}
