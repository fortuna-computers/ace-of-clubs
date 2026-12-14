// Host tests for the Markdown view's selection model (sdk/ui/md/md_select.c,
// task 9.2.18d1). Run with `make test` in kernel/. The cell is 7x14, the page
// padding 4 (see test_ui_md_layout.c). at("text") is the offset of the first
// occurrence of text in the document's decoded text.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "md_internal.h"

#define CW 7
#define CH 14
#define PAD 4

static int failures;

#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static ui_md_doc doc;
static ui_md_layout lay;

static void load(const char *src, int width)
{
    ui__md_layout_free(&lay);
    ui__md_free(&doc);
    assert(ui__md_parse(&doc, src, strlen(src)) == 0);
    assert(ui__md_layout(&lay, &doc, width, CW, CH, NULL, NULL) == 0);
}

static uint32_t at(const char *needle)
{
    const char *p = strstr(doc.text, needle);
    assert(p);
    return (uint32_t)(p - doc.text);
}

static char *sel(uint32_t a, uint32_t b)
{
    size_t len;
    char *s = ui__md_sel_text(&doc, a, b, &len);
    assert(s && len == strlen(s));
    return s;
}

// The selection from the start of `from` to the end of `to`, as text.
static void expect_text(const char *from, const char *to, const char *want)
{
    char *s = sel(at(from), at(to) + (uint32_t)strlen(to));
    if (strcmp(s, want) != 0) {
        fprintf(stderr, "sel %s..%s\ngot:  [%s]\nwant: [%s]\n", from, to, s, want);
        failures++;
    }
    free(s);
}

static void expect_all(const char *src, const char *want)
{
    load(src, 300);
    char *s = sel(0, (uint32_t)doc.text_len);
    if (strcmp(s, want) != 0) {
        fprintf(stderr, "src: %s\ngot:  [%s]\nwant: [%s]\n", src, s, want);
        failures++;
    }
    free(s);
}

static const ui_md_frag *frag_with(const char *text)
{
    for (int i = 0; i < lay.nfrags; i++) {
        const ui_md_frag *f = &lay.frags[i];
        const char *t = (f->gen ? lay.gen : doc.text) + f->off;
        if ((int)f->len == (int)strlen(text) && strncmp(t, text, f->len) == 0) return f;
    }
    return NULL;
}

static int frag_index(const char *text)
{
    const ui_md_frag *f = frag_with(text);
    return f ? (int)(f - lay.frags) : -1;
}

static void word(uint32_t pos, const char *want)
{
    uint32_t a, b;
    ui__md_word_at(&doc, pos, &a, &b);
    char got[64];
    snprintf(got, sizeof got, "%.*s", (int)(b - a), doc.text + a);
    if (strcmp(got, want) != 0) {
        fprintf(stderr, "word at %u: got [%s] want [%s]\n", pos, got, want);
        failures++;
    }
}

static void test_pos_at(void)
{
    load("hello world\n\nsecond", 300);
    const ui_md_frag *f = &lay.frags[0];   // "hello world" at (4, 4)
    uint32_t base = f->off;
    CHECK(ui__md_pos_at(&lay, &doc, PAD + 1, PAD + 2) == base);             // left half of 'h'
    CHECK(ui__md_pos_at(&lay, &doc, PAD + 5, PAD + 2) == base + 1);         // right half of 'h'
    CHECK(ui__md_pos_at(&lay, &doc, PAD + 3 * CW + 2, PAD + 2) == base + 3);
    CHECK(ui__md_pos_at(&lay, &doc, -10, PAD + 2) == base);                 // left of the line
    CHECK(ui__md_pos_at(&lay, &doc, 290, PAD + 2) == base + 11);            // right of it
    CHECK(ui__md_pos_at(&lay, &doc, 50, -5) == 0);                          // above the page
    CHECK(ui__md_pos_at(&lay, &doc, 50, 5000) == doc.text_len);             // below
    // The gap between the paragraphs: the next line's start.
    CHECK(ui__md_pos_at(&lay, &doc, 50, PAD + CH + 3) == at("second"));

    // A wrapped paragraph: the second line gives offsets after the first's.
    load("aaa bbb ccc", PAD * 2 + 6 * CW);
    CHECK(lay.nfrags == 3);
    CHECK(ui__md_pos_at(&lay, &doc, PAD + 1, lay.frags[1].y + 1) == at("bbb"));
    CHECK(ui__md_pos_at(&lay, &doc, PAD + 1, lay.frags[2].y + 1) == at("ccc"));

    // UTF-8: always on a boundary.
    load("é•é x", 300);
    for (int x = 0; x < 60; x++) {
        uint32_t p = ui__md_pos_at(&lay, &doc, x, PAD + 1);
        CHECK(p == 0 || p == 2 || p == 5 || p == 7 || p == 8 || p == 9);
    }

    // A bullet gives the item's first text offset.
    load("- one\n- two", 300);
    CHECK(frag_with("•") == NULL);          // no fancy font here: "*"
    const ui_md_frag *b = frag_with("*");
    assert(b);
    CHECK(ui__md_pos_at(&lay, &doc, b->x + 1, b->y + 1) == at("one"));
    CHECK(ui__md_pos_at(&lay, &doc, 1, b->y + 1) == at("one"));

    // A 2-column table: column 2 gives an offset in cell 2's text.
    load("| h1 | h2 |\n|---|---|\n| a | bcd |", 300);
    const ui_md_frag *c = frag_with("bcd");
    assert(c);
    uint32_t p = ui__md_pos_at(&lay, &doc, c->x + CW + 1, c->y + 1);
    CHECK(p == at("bcd") + 1);
    const ui_md_frag *a_ = frag_with("a");
    p = ui__md_pos_at(&lay, &doc, a_->x + 1, a_->y + 1);
    CHECK(p == a_->off);
    // Between the cells: the nearer edge.
    int gap_x = a_->x + CW;                 // just past the 'a' cell's text
    p = ui__md_pos_at(&lay, &doc, gap_x + 2, a_->y + 1);
    CHECK(p == a_->off + 1);
}

static void test_word_at(void)
{
    load("foo bar\n\nend\n\nNext snake_case a.b é1", 300);
    word(at("bar") + 1, "bar");
    word(at("foo") + 3, " ");               // at the space
    word(at("bar") + 3 - 1, "bar");         // on the last letter
    word(at("end"), "end");
    word(at("snake_case") + 4, "snake_case");
    word(at("a.b"), "a");
    word(at("a.b") + 1, ".");
    word(at("a.b") + 2, "b");
    word(at("é1") + 2, "é1");               // non-ASCII is a word character
    // The last block's end gives its last word, never the next block's.
    word((uint32_t)doc.text_len, "é1");
    // "end" and "Next" abut: the end of "end" is the start of "Next".
    uint32_t a, b;
    ui__md_word_at(&doc, at("end") + 3, &a, &b);
    CHECK(b - a == 4);                      // the code point at pos wins: "Next"
    ui__md_word_at(&doc, at("end") + 2, &a, &b);
    CHECK(a == at("end") && b == at("end") + 3);   // never merges
}

static void test_frag_sel(void)
{
    uint32_t f, t;
    load("plain **bold** end", 300);
    int ip = frag_index("plain ");
    int ib = frag_index("bold");
    int ie = frag_index(" end");
    assert(ip >= 0 && ib >= 0 && ie >= 0);
    // Inside one fragment.
    CHECK(ui__md_frag_sel(&lay, ip, 1, 3, &f, &t) && f == 1 && t == 3);
    // Crossing plain/bold: two fragments partly selected.
    uint32_t a = at("bold") - 2, b = at("bold") + 2;
    CHECK(ui__md_frag_sel(&lay, ip, a, b, &f, &t) && f == 4 && t == 6);
    CHECK(ui__md_frag_sel(&lay, ib, a, b, &f, &t) && f == 0 && t == 2);
    CHECK(!ui__md_frag_sel(&lay, ie, a, b, &f, &t));

    // A link wrapped over two lines, selected through the wrap.
    load("see [one two three](u) now", PAD * 2 + 9 * CW);
    uint32_t la = at("one"), lb = at("three") + 5;
    int hit = 0;
    for (int i = 0; i < lay.nfrags; i++)
        if (lay.frags[i].link >= 0 && ui__md_frag_sel(&lay, i, la, lb, &f, &t)) hit++;
    CHECK(hit >= 2);

    // A bullet is selected only when its item's first character is.
    load("- one\n- two", 300);
    int ib0 = frag_index("*");
    assert(ib0 >= 0);
    CHECK(ui__md_frag_sel(&lay, ib0, at("one"), at("one") + 1, &f, &t) && f == 0 && t == 1);
    CHECK(!ui__md_frag_sel(&lay, ib0, at("one") + 1, at("one") + 2, &f, &t));

    // The alt text's "]" with its last character.
    load("![alt](i.png)", 300);
    int close = -1;
    for (int i = 0; i < lay.nfrags; i++)
        if (lay.frags[i].gen && lay.frags[i].off == 1) close = i;
    assert(close >= 0);
    CHECK(ui__md_frag_sel(&lay, close, 0, 3, &f, &t));
    CHECK(!ui__md_frag_sel(&lay, close, 0, 2, &f, &t));
}

static void *no_memory(void *p, size_t n) { (void)p; (void)n; return NULL; }

static void test_sel_text(void)
{
    expect_all("# Title\n\npara one\n\n- a\n- b\n\n1. x\n2. y",
               "Title\n\npara one\n\n- a\n- b\n\n1. x\n2. y");
    expect_all("- a\n  - b\n    - c\n- d", "- a\n  - b\n    - c\n- d");
    expect_all("- [ ] todo\n- [x] done", "[ ] todo\n[x] done");
    expect_all("one  \ntwo", "one\ntwo");
    expect_all("```\nl1\n  l2\n```", "l1\n  l2");
    expect_all("> quoted\n\nafter\n\n---\n\nlast", "quoted\n\nafter\n\nlast");
    expect_all("| h1 | h2 |\n|---|---|\n| a | b |", "h1\th2\na\tb");
    expect_all("**bold** and [link](u)", "bold and link");
    expect_all("![alt](i.png)", "[alt]");

    load("- rest-of-a\n- start-of-b", 300);
        expect_text("rest", "start", "- rest-of-a\n- start");
    expect_text("est-of-a", "start", "est-of-a\n- start");

    load("para one\n\npara two", 300);
    char *s = sel(5, 5);
    CHECK(strcmp(s, "") == 0);
    free(s);
    size_t len = 99;
    s = ui__md_sel_text(&doc, 3, 3, &len);
    CHECK(s && len == 0);
    free(s);

    // Only the cells the selection meets.
    load("| h1 | h2 |\n|---|---|\n| a | b |\n| c | d |", 300);
    expect_text("b", "c", "b\nc");
    expect_text("h2", "a", "h2\na");

    // A failing allocation.
    load("hello", 300);
    void *(*saved)(void *, size_t) = ui__md_realloc;
    ui__md_realloc = no_memory;
    errno = 0;
    CHECK(ui__md_sel_text(&doc, 0, (uint32_t)doc.text_len, NULL) == NULL && errno == ENOMEM);
    ui__md_realloc = saved;
}

int main(void)
{
    test_pos_at();
    test_word_at();
    test_frag_sel();
    test_sel_text();
    ui__md_layout_free(&lay);
    ui__md_free(&doc);
    if (failures) {
        fprintf(stderr, "test_ui_md_select: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_ui_md_select: ok\n");
    return 0;
}
