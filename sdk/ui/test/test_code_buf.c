// Host tests of the code editor's text buffer (sdk/ui/code/code_buf.c).
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "code/code_buf.h"

static code_buf *mk(const char *s)
{
    code_buf *b = code_buf_new();
    assert(b != NULL);
    assert(code_buf_set(b, s, strlen(s), NULL) == 0);
    return b;
}

static void expect(code_buf *b, const char *want)
{
    size_t len;
    char *t = code_buf_text(b, &len);
    if (strcmp(t, want) != 0 || len != strlen(want)) {
        fprintf(stderr, "text: got \"%s\", want \"%s\"\n", t, want);
        abort();
    }
    free(t);
}

static ui_code_pos P(int l, int c)
{
    return (ui_code_pos){l, c};
}

static void type(code_buf *b, ui_code_pos *at, const char *s)
{
    for (; *s; s++) {
        char one[2] = {*s, 0};
        assert(code_buf_replace(b, *at, *at, one, CODE_EDIT_TYPE, at) == 0);
    }
}

static void test_range(void)
{
    code_buf *b = mk("one\ntwo\nthree");
    size_t len = 99;
    char *t = code_buf_range(b, P(1, 1), P(1, 1), &len);   // empty
    assert(t != NULL && len == 0 && t[0] == '\0');
    free(t);
    t = code_buf_range(b, P(0, 1), P(0, 3), &len);          // inside a line
    assert(strcmp(t, "ne") == 0 && len == 2);
    free(t);
    t = code_buf_range(b, P(0, 2), P(2, 2), &len);          // across lines
    assert(strcmp(t, "e\ntwo\nth") == 0 && len == 8);
    free(t);
    t = code_buf_range(b, P(0, 0), P(2, 5), NULL);          // to the end, len not wanted
    assert(strcmp(t, "one\ntwo\nthree") == 0);
    free(t);
    code_buf_free(b);
}

static void test_roundtrip(void)
{
    const char *t[] = {"", "a", "a\n", "a\nb\n", "\n\n"};
    int lines[] = {1, 1, 2, 3, 3};
    for (int i = 0; i < 5; i++) {
        code_buf *b = mk(t[i]);
        expect(b, t[i]);
        assert(code_buf_lines(b) == lines[i]);
        assert(!code_buf_modified(b) && !code_buf_can_undo(b));
        code_buf_free(b);
    }
}

static void test_sanitize(void)
{
    size_t rep = 9;
    code_buf *b = code_buf_new();
    code_buf_set(b, "a\r\nb\r", 5, &rep);
    expect(b, "a\nb");
    assert(rep == 0);
    code_buf_set(b, "a\xffz", 3, &rep);
    expect(b, "a\xEF\xBF\xBDz");
    assert(rep == 1);
    code_buf_set(b, "ok\xE2\x82", 4, &rep);   // truncated 3-byte sequence
    expect(b, "ok\xEF\xBF\xBD\xEF\xBF\xBD");
    assert(rep == 2);
    code_buf_set(b, "\xC3\xA9x", 3, &rep);   // valid é stays
    expect(b, "\xC3\xA9x");
    assert(rep == 0);
    code_buf_set(b, "a\0b", 3, &rep);
    assert(rep == 1);
    code_buf_free(b);
}

static void test_clamp_moves(void)
{
    code_buf *b = mk("h\xC3\xA9llo\nxy");
    ui_code_pos p = code_buf_clamp(b, P(99, 0));
    assert(p.line == 1 && p.col == 0);
    p = code_buf_clamp(b, P(1, 50));
    assert(p.line == 1 && p.col == 2);
    p = code_buf_clamp(b, P(0, 2));   // inside é
    assert(p.line == 0 && p.col == 1);
    p = code_buf_clamp(b, P(-3, -3));
    assert(p.line == 0 && p.col == 0);
    p = code_buf_next(b, P(0, 1));
    assert(p.col == 3);
    p = code_buf_prev(b, P(0, 3));
    assert(p.col == 1);
    p = code_buf_next(b, P(0, 6));   // line end -> next line
    assert(p.line == 1 && p.col == 0);
    p = code_buf_prev(b, P(1, 0));
    assert(p.line == 0 && p.col == 6);
    p = code_buf_next(b, P(1, 2));   // end of text stays
    assert(p.line == 1 && p.col == 2);
    code_buf_free(b);

    b = mk("foo.bar  baz\nx");
    p = code_buf_word_next(b, P(0, 0));
    assert(p.col == 3 + 1);   // after "foo", skips "."
    p = code_buf_word_next(b, P(0, 4));
    assert(p.col == 9);
    p = code_buf_word_prev(b, P(0, 9));
    assert(p.col == 4);
    p = code_buf_word_prev(b, P(0, 4));
    assert(p.col == 0);
    p = code_buf_word_prev(b, P(1, 0));
    assert(p.line == 0 && p.col == 12);
    ui_code_pos f, t;
    code_buf_word_at(b, P(0, 5), &f, &t);
    assert(f.col == 4 && t.col == 7);
    code_buf_word_at(b, P(0, 3), &f, &t);   // on the "."
    assert(f.col == 3 && t.col == 4);
    code_buf_word_at(b, P(0, 8), &f, &t);   // blanks
    assert(f.col == 7 && t.col == 9);
    code_buf_free(b);
}

static void test_replace(void)
{
    code_buf *b = mk("hello\nworld");
    ui_code_pos end;
    assert(code_buf_replace(b, P(0, 5), P(1, 0), "", CODE_EDIT_BLOCK, &end) == 0);   // join
    expect(b, "helloworld");
    assert(end.line == 0 && end.col == 5 && code_buf_lines(b) == 1);
    assert(code_buf_replace(b, P(0, 5), P(0, 5), "\n", CODE_EDIT_BLOCK, &end) == 0);   // split
    expect(b, "hello\nworld");
    assert(end.line == 1 && end.col == 0);
    assert(code_buf_replace(b, P(0, 2), P(0, 2), "x\ny\n", CODE_EDIT_BLOCK, &end) == 0);
    expect(b, "hex\ny\nllo\nworld");
    assert(end.line == 2 && end.col == 0);
    assert(code_buf_replace(b, P(1, 0), P(0, 1), "\r", CODE_EDIT_BLOCK, &end) == 0);   // reversed, '\r' dropped
    expect(b, "hy\nllo\nworld");
    assert(code_buf_replace(b, P(0, 0), P(0, 0), "", CODE_EDIT_BLOCK, &end) == 0);   // no-op: no step
    assert(code_buf_modified(b));
    code_buf_free(b);
}

static int steps_to_empty(code_buf *b)
{
    int n = 0;
    while (code_buf_undo(b, NULL, NULL) == 1)
        n++;
    return n;
}

static void test_undo_runs(void)
{
    code_buf *b = mk("");
    ui_code_pos at = P(0, 0);
    type(b, &at, "foo bar");
    expect(b, "foo bar");
    ui_code_pos sa, sb;
    assert(code_buf_undo(b, &sa, &sb) == 1);
    expect(b, "foo");
    assert(sa.col == 3 && sb.col == 3);
    assert(code_buf_undo(b, &sa, &sb) == 1);
    expect(b, "");
    assert(!code_buf_can_undo(b) && code_buf_can_redo(b));
    assert(code_buf_redo(b, &sa, &sb) == 1);
    expect(b, "foo");
    assert(sa.col == 3 && sb.col == 3);
    code_buf_free(b);

    // Backspace x3: one step; type then delete: two steps.
    b = mk("abcdef");
    ui_code_pos e = P(0, 6);
    for (int i = 0; i < 3; i++) {
        ui_code_pos from = code_buf_prev(b, e);
        assert(code_buf_replace(b, from, e, "", CODE_EDIT_DELETE, &e) == 0);
    }
    expect(b, "abc");
    assert(code_buf_undo(b, &sa, &sb) == 1);
    expect(b, "abcdef");
    assert(sa.col == 3 && sb.col == 6);   // the restored text is selected
    assert(steps_to_empty(b) == 0);
    // Delete forward x2: one step.
    assert(code_buf_redo(b, NULL, NULL) == 1);
    code_buf_undo(b, NULL, NULL);
    for (int i = 0; i < 2; i++)
        assert(code_buf_replace(b, P(0, 1), P(0, 2), "", CODE_EDIT_DELETE, NULL) == 0);
    expect(b, "adef");
    assert(code_buf_undo(b, NULL, NULL) == 1);
    expect(b, "abcdef");
    code_buf_free(b);

    b = mk("");
    at = P(0, 0);
    type(b, &at, "ab");
    assert(code_buf_replace(b, P(0, 1), P(0, 2), "", CODE_EDIT_DELETE, NULL) == 0);
    assert(steps_to_empty(b) == 2);
    code_buf_free(b);

    // break_run splits typing.
    b = mk("");
    at = P(0, 0);
    type(b, &at, "ab");
    code_buf_break_run(b);
    type(b, &at, "cd");
    assert(steps_to_empty(b) == 2);
    code_buf_free(b);

    // Paste is one step and never merges.
    b = mk("");
    code_buf_replace(b, P(0, 0), P(0, 0), "one two\nthree", CODE_EDIT_BLOCK, &at);
    code_buf_replace(b, at, at, "!", CODE_EDIT_BLOCK, &at);
    assert(steps_to_empty(b) == 2);
    code_buf_free(b);

    // A group of 5 edits: one step.
    b = mk("a\nb\nc\nd\ne");
    code_buf_group_begin(b);
    for (int i = 0; i < 5; i++)
        code_buf_replace(b, P(i, 0), P(i, 0), "  ", CODE_EDIT_BLOCK, NULL);
    code_buf_group_end(b);
    expect(b, "  a\n  b\n  c\n  d\n  e");
    assert(code_buf_undo(b, NULL, NULL) == 1);
    expect(b, "a\nb\nc\nd\ne");
    assert(!code_buf_can_undo(b));
    assert(code_buf_redo(b, NULL, NULL) == 1);
    expect(b, "  a\n  b\n  c\n  d\n  e");
    code_buf_free(b);

    // A new edit after undo drops redo.
    b = mk("");
    at = P(0, 0);
    type(b, &at, "x");
    code_buf_undo(b, NULL, NULL);
    assert(code_buf_can_redo(b));
    at = P(0, 0);
    type(b, &at, "y");
    assert(!code_buf_can_redo(b));
    assert(code_buf_redo(b, NULL, NULL) == 0);
    expect(b, "y");
    code_buf_free(b);
}

static void test_save_point(void)
{
    code_buf *b = mk("");
    ui_code_pos at = P(0, 0);
    assert(!code_buf_modified(b));
    type(b, &at, "ab");
    assert(code_buf_modified(b));
    code_buf_set_saved(b, true);
    assert(!code_buf_modified(b));
    type(b, &at, "cd");   // must not merge into the saved step
    assert(code_buf_modified(b));
    code_buf_undo(b, NULL, NULL);
    expect(b, "ab");
    assert(!code_buf_modified(b));
    code_buf_undo(b, NULL, NULL);
    assert(code_buf_modified(b));
    code_buf_redo(b, NULL, NULL);
    code_buf_redo(b, NULL, NULL);
    assert(code_buf_modified(b));
    code_buf_set_saved(b, true);
    assert(!code_buf_modified(b));
    code_buf_set_saved(b, false);
    assert(code_buf_modified(b));
    code_buf_free(b);

    // Redo after undo past the save point drops the saved redo tail.
    b = mk("");
    at = P(0, 0);
    type(b, &at, "a");
    code_buf_break_run(b);
    type(b, &at, "b");
    code_buf_set_saved(b, true);
    code_buf_undo(b, NULL, NULL);
    code_buf_undo(b, NULL, NULL);
    at = P(0, 0);
    type(b, &at, "z");   // drops both redo steps, with the saved one
    assert(code_buf_modified(b));
    code_buf_free(b);
}

static void test_cap(void)
{
    code_buf *b = mk("");
    char *big = malloc(300 * 1024 + 1);
    memset(big, 'x', 300 * 1024);
    big[300 * 1024] = '\0';
    code_buf_replace(b, P(0, 0), P(0, 0), big, CODE_EDIT_BLOCK, NULL);
    assert(code_buf_can_undo(b));   // kept alone
    assert(code_buf_modified(b));   // saved at the empty text, still reachable
    for (int i = 0; i < 10; i++)
        code_buf_replace(b, P(0, 0), P(0, 0), "y", CODE_EDIT_BLOCK, NULL);
    // The big step went (the cap drops the oldest first), and the empty text, the save point, with it.
    int n = steps_to_empty(b);
    assert(n >= 1 && n <= 10);
    assert(code_buf_modified(b));
    code_buf_set_saved(b, true);
    assert(!code_buf_modified(b));
    code_buf_free(b);

    b = mk("");
    memset(big, 'x', 1000);
    big[1000] = '\0';
    for (int i = 0; i < 600; i++)
        code_buf_replace(b, P(0, 0), P(0, 0), big, CODE_EDIT_BLOCK, NULL);
    n = steps_to_empty(b);
    assert(n > 100 && n * 1000 <= CODE_UNDO_CAP);
    free(big);
    code_buf_free(b);
}

static void test_find(void)
{
    code_buf *b = mk("foo foobar Foo\nxFOOx\n\xC3\x89 foo(");
    ui_code_pos f, t;
    bool w;
    assert(code_buf_find(b, "foo", P(0, 0), 0, &f, &t, &w) == 1);
    assert(f.line == 0 && f.col == 0 && t.col == 3 && !w);
    assert(code_buf_find(b, "foo", P(0, 1), 0, &f, &t, &w) == 1 && f.col == 4);
    assert(code_buf_find(b, "foo", P(0, 5), 0, &f, &t, &w) == 1 && f.line == 2 && f.col == 3);
    assert(code_buf_find(b, "foo", P(2, 4), 0, &f, &t, &w) == 1 && f.line == 0 && f.col == 0 && w);
    assert(code_buf_find(b, "foo", P(0, 0), CODE_FIND_ICASE, &f, &t, &w) == 1 && f.col == 0);
    assert(code_buf_find(b, "foo", P(0, 5), CODE_FIND_ICASE, &f, &t, &w) == 1 && f.col == 11);
    assert(code_buf_find(b, "\xC3\xA9", P(0, 0), CODE_FIND_ICASE, &f, &t, &w) == 0);   // É not folded
    assert(code_buf_find(b, "foo", P(0, 1), CODE_FIND_WORD, &f, &t, &w) == 1 && f.line == 2 && f.col == 3 && !w);
    assert(code_buf_find(b, "foo", P(2, 4), CODE_FIND_WORD, &f, &t, &w) == 1 && f.line == 0 && f.col == 0 && w);
    assert(code_buf_find(b, "foo", P(0, 1), CODE_FIND_WORD, &f, &t, NULL) == 1);
    assert(code_buf_find(b, "foo", P(0, 5), CODE_FIND_WORD, &f, &t, &w) == 1 && f.line == 2 && f.col == 3);
    assert(code_buf_find(b, "foo", P(2, 0), CODE_FIND_BACKWARD, &f, &t, &w) == 1 && f.line == 0 && f.col == 4 && !w);
    assert(code_buf_find(b, "foo", P(0, 0), CODE_FIND_BACKWARD, &f, &t, &w) == 1 && f.line == 2 && w);
    assert(code_buf_find(b, "foo", P(0, 11), CODE_FIND_BACKWARD, &f, &t, &w) == 1 && f.col == 4);
    assert(code_buf_find(b, "nope", P(0, 0), 0, &f, &t, &w) == 0);
    assert(code_buf_find(b, "nope", P(0, 0), CODE_FIND_BACKWARD, &f, &t, &w) == 0);
    errno = 0;
    assert(code_buf_find(b, "a\nb", P(0, 0), 0, &f, &t, &w) == -1 && errno == EINVAL);
    errno = 0;
    assert(code_buf_find(b, "", P(0, 0), 0, &f, &t, &w) == -1 && errno == EINVAL);
    code_buf_free(b);

    b = mk("a.foo( x");
    assert(code_buf_find(b, "foo", P(0, 0), CODE_FIND_WORD, &f, &t, &w) == 1 && f.col == 2);
    code_buf_free(b);

    // replace all
    b = mk("aa a\nxaax\nb");
    assert(code_buf_replace_all(b, "a", "aa", 0) == 5);
    expect(b, "aaaa aa\nxaaaax\nb");
    assert(code_buf_undo(b, NULL, NULL) == 1);
    expect(b, "aa a\nxaax\nb");
    assert(!code_buf_can_undo(b));
    assert(code_buf_replace_all(b, "q", "z", 0) == 0);
    assert(!code_buf_can_undo(b));
    assert(code_buf_replace_all(b, "AA", "-", CODE_FIND_ICASE) == 2);
    expect(b, "- a\nx-x\nb");
    assert(code_buf_replace_all(b, "x", "1\n2", 0) == 2);
    expect(b, "- a\n1\n2-1\n2\nb");
    code_buf_free(b);
}

static struct {
    int calls, line, old_n, new_n;
} hk;

static void hook(void *u, int line, int old_n, int new_n)
{
    (void)u;
    hk.calls++;
    hk.line = line;
    hk.old_n = old_n;
    hk.new_n = new_n;
}

static void test_hook(void)
{
    code_buf *b = code_buf_new();
    code_buf_on_change(b, hook, NULL);
    code_buf_set(b, "a\nb\nc", 5, NULL);
    assert(hk.calls == 1 && hk.line == 0 && hk.old_n == 1 && hk.new_n == 3);
    code_buf_replace(b, P(1, 0), P(1, 0), "x", CODE_EDIT_TYPE, NULL);
    assert(hk.line == 1 && hk.old_n == 1 && hk.new_n == 1);
    code_buf_replace(b, P(1, 1), P(1, 1), "\n", CODE_EDIT_BLOCK, NULL);   // split
    assert(hk.line == 1 && hk.old_n == 1 && hk.new_n == 2);
    code_buf_replace(b, P(1, 1), P(2, 0), "", CODE_EDIT_BLOCK, NULL);   // join
    assert(hk.line == 1 && hk.old_n == 2 && hk.new_n == 1);
    int calls = hk.calls;
    code_buf_undo(b, NULL, NULL);
    assert(hk.calls == calls + 1 && hk.old_n == 1 && hk.new_n == 2);
    code_buf_free(b);
}

int main(void)
{
    test_range();
    test_roundtrip();
    test_sanitize();
    test_clamp_moves();
    test_replace();
    test_undo_runs();
    test_save_point();
    test_cap();
    test_find();
    test_hook();
    puts("test_code_buf: ok");
    return 0;
}
