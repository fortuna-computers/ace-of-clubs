// Host tests for the text area's layout and append (sdk/ui, task 9.2.11):
// ui_rows.c and ui__edit_append, both pure. Run with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui_internal.h"

// Lay out s and check the row starts (the list ends with -1).
static ui_rows lay(const char *s, int cells, bool wrap, const int *starts)
{
    ui_rows r = { 0 };
    assert(ui__rows_layout(&r, s, cells, wrap) == 0);
    int n = 0;
    while (starts[n] >= 0)
        n++;
    assert(r.n == n);
    for (int i = 0; i < n; i++)
        assert(r.start[i] == (size_t)starts[i]);
    return r;
}

#define ROWS(...) ((const int[]){ __VA_ARGS__, -1 })

static void test_layout(void)
{
    ui_rows r = lay("", 10, true, ROWS(0));
    assert(r.widest == 0);
    ui__rows_free(&r);
    r = lay("a\n", 10, true, ROWS(0, 2));
    ui__rows_free(&r);
    r = lay("a\n\nb", 10, true, ROWS(0, 2, 3));
    ui__rows_free(&r);
    // Wrap at the last space; the space stays at the row's end.
    r = lay("hello world", 8, true, ROWS(0, 6));
    ui__rows_free(&r);
    r = lay("ab cd ef", 5, true, ROWS(0, 6));   // "ab cd " then "ef"
    ui__rows_free(&r);
    // A word longer than the width is cut at the edge.
    r = lay("abcdefghij", 4, true, ROWS(0, 4, 8));
    ui__rows_free(&r);
    r = lay("ab abcdefgh", 4, true, ROWS(0, 3, 7));   // "ab ", "abcd", "efgh"
    ui__rows_free(&r);
    // Exactly `cells` cells: one row, no empty one after it.
    r = lay("abcd", 4, true, ROWS(0));
    ui__rows_free(&r);
    // Trailing spaces stick out and don't make a row.
    r = lay("abcd   ", 4, true, ROWS(0));
    ui__rows_free(&r);
    r = lay("abcd   ef", 4, true, ROWS(0, 7));
    ui__rows_free(&r);
    // A tab expands to the next multiple of 8, and wraps when it doesn't fit.
    r = lay("a\tb", 20, true, ROWS(0));
    assert(r.widest == 9);
    assert(ui__rows_col(&r, "a\tb", 0, 2) == 8);
    ui__rows_free(&r);
    r = lay("abcde\tfg", 10, true, ROWS(0));   // the tab ends at 8; f and g fit
    ui__rows_free(&r);
    r = lay("abcdefgh\tx", 10, true, ROWS(0, 8));   // the tab would end at 16
    ui__rows_free(&r);
    // Multi-byte UTF-8: one cell each.
    r = lay("\xc3\xa7\xc3\xa7\xc3\xa7\xc3\xa7\xc3\xa7", 2, true, ROWS(0, 4, 8));
    ui__rows_free(&r);
    // Width 1: one code point per row.
    r = lay("abc", 1, true, ROWS(0, 1, 2));
    ui__rows_free(&r);
    // NOWRAP: one row per line, the widest line counts.
    r = lay("abcdefghij\nab\n", 4, false, ROWS(0, 11, 14));
    assert(r.widest == 10);
    ui__rows_free(&r);
}

static void test_find_and_cols(void)
{
    const char *s = "hello world\nab";
    ui_rows r = { 0 };
    assert(ui__rows_layout(&r, s, 8, true) == 0);   // rows at 0, 6, 12
    assert(r.n == 3 && r.start[1] == 6 && r.start[2] == 12);
    assert(ui__rows_find(&r, s, 0, false) == 0);
    assert(ui__rows_find(&r, s, 5, false) == 0);
    // Wrap break: byte 6 starts row 1 and ends row 0.
    assert(ui__rows_find(&r, s, 6, false) == 1);
    assert(ui__rows_find(&r, s, 6, true) == 0);
    // After a '\n' (hard break) row_end changes nothing.
    assert(ui__rows_find(&r, s, 12, false) == 2);
    assert(ui__rows_find(&r, s, 12, true) == 2);
    assert(ui__rows_find(&r, s, 14, false) == 2);
    // Row ends.
    assert(ui__rows_end(&r, s, 0) == 6);
    assert(ui__rows_end(&r, s, 1) == 11);
    assert(ui__rows_end(&r, s, 2) == 14);
    // col / byte round trip.
    assert(ui__rows_col(&r, s, 1, 9) == 3);
    assert(ui__rows_byte(&r, s, 1, 3) == 9);
    assert(ui__rows_byte(&r, s, 1, 0) == 6);
    // A column past the end clamps to the row's end.
    assert(ui__rows_byte(&r, s, 1, 50) == 11);
    assert(ui__rows_byte(&r, s, 0, 50) == 6);
    ui__rows_free(&r);

    // A column inside a tab goes to its nearer side.
    s = "a\tb";
    assert(ui__rows_layout(&r, s, 20, true) == 0);
    assert(ui__rows_byte(&r, s, 0, 1) == 1);
    assert(ui__rows_byte(&r, s, 0, 4) == 1);   // the tab spans columns 1-8: 4 is nearer its start
    assert(ui__rows_byte(&r, s, 0, 5) == 2);
    assert(ui__rows_byte(&r, s, 0, 8) == 2);
    assert(ui__rows_byte(&r, s, 0, 9) == 3);
    ui__rows_free(&r);
}

// ---- ui__edit_append ----------------------------------------------------------------

static void edit_is(ui_edit *e, const char *text, size_t cur, size_t anchor)
{
    assert(strcmp(ui__edit_str(e), text) == 0);
    assert(e->cur == cur && e->anchor == anchor);
}

static void test_append(void)
{
    ui_edit e = { 0 };
    // No limit.
    assert(ui__edit_append(&e, "ab\n") == 0);
    assert(ui__edit_append(&e, "cd\n") == 0);
    edit_is(&e, "ab\ncd\n", 0, 0);
    // The cursor and the anchor stay where they are.
    e.cur = 4;
    e.anchor = 1;
    assert(ui__edit_append(&e, "ef") == 0);
    edit_is(&e, "ab\ncd\nef", 4, 1);
    // Under the limit.
    e.max = 20;
    assert(ui__edit_append(&e, "\ngh") == 0);
    edit_is(&e, "ab\ncd\nef\ngh", 4, 1);
    // Over it: whole lines go from the start; cur and anchor move back, or to 0.
    e.max = 8;
    assert(ui__edit_append(&e, "\n") == 0);   // 12 bytes: drop "ab\n" and "cd\n"
    edit_is(&e, "ef\ngh\n", 0, 0);
    e.cur = 4;
    e.anchor = 3;
    assert(ui__edit_append(&e, "ij\nk") == 0);   // "ef\ngh\nij\nk" is 10: drop "ef\n"
    edit_is(&e, "gh\nij\nk", 1, 0);
    free(e.text);

    // One append longer than the limit keeps its tail, from a line start.
    ui_edit f = { .max = 6 };
    assert(ui__edit_append(&f, "aaaa\nbbb\ncc\ndd") == 0);
    edit_is(&f, "cc\ndd", 0, 0);
    free(f.text);
    // No line start fits: from a code point start.
    ui_edit g = { .max = 4 };
    assert(ui__edit_append(&g, "x\xc3\xa7\xc3\xa7\xc3\xa7") == 0);   // 7 bytes
    edit_is(&g, "\xc3\xa7\xc3\xa7", 0, 0);
    free(g.text);
    // A text ending in a newline doesn't drop to an empty result.
    ui_edit h = { .max = 1 };
    assert(ui__edit_append(&h, "abc\n") == 0);
    edit_is(&h, "\n", 0, 0);
    free(h.text);
}

int main(void)
{
    test_layout();
    test_find_and_cols();
    test_append();
    printf("test_ui_rows: all passed\n");
    return 0;
}
