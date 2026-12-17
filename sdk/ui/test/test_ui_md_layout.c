// Host tests for the Markdown view's layout (sdk/ui/md/md_layout.c, task
// 9.2.18b). Run with `make test` in kernel/. Documents are built from Markdown
// with ui__md_parse; the cell is 7x14 and the page padding 4 unless said.
//
// frags() renders the fragments as "y x "text" flags" joined by "; ", flags
// being b i c s a d (bold, italic, code, strike, alt, dim), L<n> for a link
// and g for a generated text.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "md_internal.h"
#include "../ui_utf8.h"

#define CW 7
#define CH 14
#define PAD 4

static int failures;

#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static bool fancy_font(uint32_t cp, void *ctx) { (void)cp; (void)ctx; return true; }

static ui_md_doc doc;
static ui_md_layout lay;

static void lay_out(const char *src, int width, bool fancy)
{
    ui__md_layout_free(&lay);
    ui__md_free(&doc);
    assert(ui__md_parse(&doc, src, strlen(src)) == 0);
    assert(ui__md_layout(&lay, &doc, width, CW, CH, fancy ? fancy_font : NULL, NULL) == 0);
    for (int k = 1; k < lay.nfrags; k++)      // y order, then x
        assert(lay.frags[k - 1].y < lay.frags[k].y
               || (lay.frags[k - 1].y == lay.frags[k].y && lay.frags[k - 1].x < lay.frags[k].x));
}

static const char *frags(void)
{
    static char out[8192];
    out[0] = 0;
    for (int i = 0; i < lay.nfrags; i++) {
        const ui_md_frag *f = &lay.frags[i];
        const char *t = (f->gen ? lay.gen : doc.text) + f->off;
        char fl[32] = "";
        if (f->style & UI_MD_BOLD) strcat(fl, "b");
        if (f->style & UI_MD_ITALIC) strcat(fl, "i");
        if (f->style & UI_MD_CODE) strcat(fl, "c");
        if (f->style & UI_MD_STRIKE) strcat(fl, "s");
        if (f->style & UI_MD_ALT) strcat(fl, "a");
        if (f->style & UI_MD_DIM) strcat(fl, "d");
        assert(!(f->style & UI_MD_BREAK));
        if (f->link >= 0) sprintf(fl + strlen(fl), "L%d", f->link);
        if (f->gen) strcat(fl, "g");
        sprintf(out + strlen(out), "%s%d %d \"%.*s\"%s%s", i ? "; " : "", f->y, f->x, (int)f->len, t,
                fl[0] ? " " : "", fl);
    }
    return out;
}

static void expect(const char *src, int width, const char *want)
{
    lay_out(src, width, false);
    const char *got = frags();
    if (strcmp(got, want) != 0) {
        fprintf(stderr, "src:  %s (width %d)\ngot:  %s\nwant: %s\n\n", src, width, got, want);
        failures++;
    }
}

static int count_decos(int kind)
{
    int n = 0;
    for (int i = 0; i < lay.ndecos; i++) n += lay.decos[i].kind == kind;
    return n;
}

static const ui_md_deco *deco(int kind, int nth)
{
    for (int i = 0; i < lay.ndecos; i++)
        if (lay.decos[i].kind == kind && nth-- == 0) return &lay.decos[i];
    return NULL;
}

static void test_paragraphs(void)
{
    // 10 cells of room: 2*4 + 70.
    expect("hello", 200, "4 4 \"hello\"");
    expect("aaaa bbbbb", 78, "4 4 \"aaaa bbbbb\"");
    expect("aaaa bbbbbb", 78, "4 4 \"aaaa\"; 18 4 \"bbbbbb\"");
    expect("aaaaaaaaaaaaaaa", 78, "4 4 \"aaaaaaaaaa\"; 18 4 \"aaaaa\"");
    expect("x https://example.org/long", 78,
           "4 4 \"x\"; 18 4 \"https://ex\" L0; 32 4 \"ample.org/\" L0; 46 4 \"long\" L0");
    // Mixed styles keep x contiguous; a word across runs is not split between them.
    expect("a **b** c", 200, "4 4 \"a \"; 4 18 \"b\" b; 4 25 \" c\"");
    expect("xxxxxx **bo**ld", 78, "4 4 \"xxxxxx\"; 18 4 \"bo\" b; 18 18 \"ld\"");
    expect("a  \nb", 200, "4 4 \"a\"; 18 4 \"b\"");
    expect("a\nb", 200, "4 4 \"a b\"");
    expect("![pic](p.png) x", 200, "4 4 \"[\" adg; 4 11 \"pic\" ad; 4 32 \"]\" adg; 4 39 \" x\"");
    expect("one\n\ntwo", 200, "4 4 \"one\"; 25 4 \"two\"");   // gap ch/2
}

static void test_headings(void)
{
    expect("# A\n## B\n### C\n#### D", 200,
           "4 4 \"A\" b; 29 4 \"B\" b; 53 4 \"C\" b; 74 4 \"D\" bd");
    CHECK(count_decos(UI_MD_D_RULE) == 2);
    const ui_md_deco *r1 = deco(UI_MD_D_RULE, 0), *r2 = deco(UI_MD_D_RULE, 1);
    CHECK(r1->y == 4 + 14 + 2 && r1->h == 2 && r1->x == 4 && r1->w == 192);
    CHECK(r2->y == 29 + 14 + 2 && r2->h == 1);
    // H1 after text gets ch above, not ch/2.
    lay_out("x\n# A", 200, false);
    CHECK(lay.frags[1].y == 4 + 14 + 14);
    CHECK(lay.nfrags == 2 && lay.heading_y[0] == 32 && lay.block_y[1] == 32);
    CHECK(lay.height == 32 + 14 + 2 + 2 + PAD);
    lay_out("# a\n\nx\n\n## b\n\n### c", 200, false);
    CHECK(lay.heading_y[0] < lay.heading_y[1] && lay.heading_y[1] < lay.heading_y[2]);
}

static void test_code(void)
{
    // Width 300: (300 - 8 - 8) / 7 = 40 cells per line.
    char src[200] = "```\n";
    for (int i = 0; i < 100; i++) strcat(src, "x");
    strcat(src, "\n```");
    lay_out(src, 300, false);
    CHECK(lay.nfrags == 3);
    CHECK(lay.frags[0].len == 40 && lay.frags[1].len == 40 && lay.frags[2].len == 20);
    CHECK(lay.frags[0].x == 8 && lay.frags[0].y == 8 && lay.frags[2].y == 8 + 28);
    CHECK(lay.frags[0].style & UI_MD_CODE);
    const ui_md_deco *box = deco(UI_MD_D_BOX, 0);
    CHECK(count_decos(UI_MD_D_BOX) == 1 && box->x == 4 && box->y == 4 && box->w == 292 && box->h == 3 * 14 + 8);
    CHECK(lay.height == 4 + 3 * 14 + 8 + 4);
    // A tab at column 1 skips to column 4 (3 spaces); an empty line takes a line.
    expect("```\na\tb\n\nc\n```", 300, "8 8 \"a\" c; 8 36 \"b\" c; 36 8 \"c\" c");
    // Inline code: a background 1 px wider each side.
    expect("a `bc` d", 200, "4 4 \"a \"; 4 18 \"bc\" c; 4 32 \" d\"");
    box = deco(UI_MD_D_BOX, 0);
    CHECK(count_decos(UI_MD_D_BOX) == 1 && box->x == 17 && box->w == 16 && box->y == 4 && box->h == 14);    // A span with spaces stays on one line (16.40): it moves whole to the next.
    expect("aaaaaa `bb cc`", 78, "4 4 \"aaaaaa\"; 18 4 \"bb cc\" c");
    // ... unless it is wider than the line: then it breaks like a long word.
    expect("`aa bb cc dd`", 78, "4 4 \"aa bb cc d\" c; 18 4 \"d\" c");
}

static void test_lists(void)
{
    // Depth L's text: previous text + 2 cells + the marker column (2 cells).
    expect("- a\n  - b\n    - c", 300,
           "4 18 \"*\" g; 4 32 \"a\"; 18 46 \"-\" g; 18 60 \"b\"; 32 74 \"+\" g; 32 88 \"c\"");
    lay_out("- a\n  - b\n    - c\n      - d", 300, true);
    CHECK(strstr(frags(), "\"•\" g") && strstr(frags(), "\"◦\" g"));
    CHECK(strstr(frags(), "32 74 \"▪\" g") && strstr(frags(), "46 102 \"▪\" g"));
    // Numbers right-aligned in one list: column (2 digits + 2) cells.
    expect("9. a\n10. b", 300, "4 25 \"9.\" g; 4 46 \"a\"; 18 18 \"10.\" g; 18 46 \"b\"");
    // Loose list: gaps; tight: none.
    expect("- a\n\n- b", 300, "4 18 \"*\" g; 4 32 \"a\"; 25 18 \"*\" g; 25 32 \"b\"");
    // A continuation paragraph lines up with the item's text.
    expect("1. a\n\n   more", 300, "4 18 \"1.\" g; 4 39 \"a\"; 25 39 \"more\"");
    // Task items: drawn boxes in the marker column.
    expect("- [ ] a\n- [x] b", 300, "4 32 \"a\"; 18 32 \"b\"");
    CHECK(count_decos(UI_MD_D_CHECK) == 1 && count_decos(UI_MD_D_CHECKED) == 1);
    const ui_md_deco *c = deco(UI_MD_D_CHECKED, 0);
    CHECK(c->x == 18 && c->y == 18 + 4 && c->w == 6 && c->h == 6);
    // A list after a paragraph has the block gap.
    expect("p\n\n- a", 300, "4 4 \"p\"; 25 18 \"*\" g; 25 32 \"a\"");
}

static void test_quotes(void)
{
    expect("> a\n>\n> b", 200, "4 14 \"a\"; 25 14 \"b\"");
    CHECK(count_decos(UI_MD_D_BAR) == 1);
    const ui_md_deco *bar = deco(UI_MD_D_BAR, 0);
    CHECK(bar->x == 4 && bar->w == 3 && bar->y == 4 && bar->h == 25 + 14 - 4);
    expect("> > n", 200, "4 24 \"n\"");
    CHECK(count_decos(UI_MD_D_BAR) == 2);
    CHECK(deco(UI_MD_D_BAR, 0)->x == 14 && deco(UI_MD_D_BAR, 1)->x == 4);
    expect("> a\n\nb", 200, "4 14 \"a\"; 25 4 \"b\"");
    CHECK(count_decos(UI_MD_D_BAR) == 1 && deco(UI_MD_D_BAR, 0)->h == 14);
}

static void test_tables(void)
{
    // Natural widths: "a"/"xxx" 3 cells, "bb"/"c" 2 (right-aligned). Column 0: x 4+1+4 = 9;
    // column 1: 9+21+4+1+4 = 39. Rows: y 4+1+2 = 7, then 7+14+2+1+2 = 26.
    lay_out("| a | bb |\n|---|---:|\n| xxx | c |", 400, false);
    CHECK(strcmp(frags(), "7 9 \"a\" b; 7 39 \"bb\" b; 26 9 \"xxx\"; 26 46 \"c\"") == 0);
    CHECK(count_decos(UI_MD_D_GRID) == 3 + 3);
    const ui_md_deco *g = deco(UI_MD_D_GRID, 0);
    CHECK(g->x == 4 && g->y == 4 && g->w == 1 + (21 + 8 + 1) + (14 + 8 + 1) && g->h == 1);
    CHECK(lay.height == 4 + 1 + 18 + 1 + 18 + 1 + 4);

    // Centered: "c" in a 3-cell column moves by one cell.
    lay_out("| aaa |\n|:-:|\n| c |", 400, false);
    CHECK(strcmp(frags(), "7 9 \"aaa\" b; 26 16 \"c\"") == 0);

    // Shrink in proportion: 20 and 10 cells into room for 15 cells:
    // 2*4 + 3*1 + 4*4 + 15*7 = 132 px.
    lay_out("| aaaaaaaaaaaaaaaaaaaa | bbbbbbbbbb |\n|-|-|\n| x | y |", 132, false);
    CHECK(strcmp(frags(), "7 9 \"aaaaaaaaaa\" b; 7 88 \"bbbbb\" b; 21 9 \"aaaaaaaaaa\" b; 21 88 \"bbbbb\" b; "
                          "40 9 \"x\"; 40 88 \"y\"") == 0);
    // Wrapped cells grow their row: header 2 lines.
    CHECK(deco(UI_MD_D_GRID, 1)->y == 4 + 1 + 28 + 4);

    // Below the minimum (4 cells a column): laid out at the minimum and cut.
    lay_out("| aaaaaaaa | bbbbbbbb | cccccccc |\n|-|-|-|\n| x | y | z |", 80, false);
    for (int i = 0; i < lay.nfrags; i++) {
        int n = (int)lay.frags[i].len;
        CHECK(lay.frags[i].x + n * CW <= 80 - PAD);
    }
    for (int i = 0; i < lay.ndecos; i++) CHECK(lay.decos[i].x + lay.decos[i].w <= 80 - PAD);
    CHECK(count_decos(UI_MD_D_GRID) < 3 + 4);
    CHECK(strstr(frags(), "\"aaaa\" b") != NULL);
}

static void test_hits(void)
{
    lay_out("see [the link](u) now", 300, false);
    CHECK(lay.nhits == 1);
    CHECK(lay.hits[0].x == 4 + 4 * CW && lay.hits[0].y == 4 && lay.hits[0].w == 8 * CW && lay.hits[0].h == CH);
    CHECK(ui__md_hit_at(&lay, 4 + 4 * CW, 4) == 0);                 // left edge
    CHECK(ui__md_hit_at(&lay, 4 + 12 * CW - 1, 17) == 0);           // inside, bottom-right
    CHECK(ui__md_hit_at(&lay, 4 + 12 * CW, 4) == -1);               // right edge is out
    CHECK(ui__md_hit_at(&lay, 4 + 4 * CW - 1, 4) == -1);
    // Wrapped over two lines ("xxxxxx aa" / "bb cc"): two hits with the same
    // link; `code` inside is part of it.
    lay_out("xxxxxx [aa `bb` cc](u)", 78, false);
    CHECK(lay.nhits == 2 && lay.hits[0].link == 0 && lay.hits[1].link == 0);
    CHECK(lay.hits[0].y == 4 && lay.hits[0].x == 4 + 7 * CW && lay.hits[0].w == 2 * CW);
    CHECK(lay.hits[1].y == 18 && lay.hits[1].x == 4 && lay.hits[1].w == 5 * CW);
    CHECK(ui__md_hit_at(&lay, 50, 30) == -1);                       // past the second piece
    // Document order.
    lay_out("[a](1)\n\n| [b](2) |\n|-|\n| x |\n\n[c](3)", 300, false);
    CHECK(lay.nhits == 3 && lay.hits[0].link == 0 && lay.hits[1].link == 1 && lay.hits[2].link == 2);
    CHECK(lay.hits[0].y < lay.hits[1].y && lay.hits[1].y < lay.hits[2].y);
}

static void test_first_frag(void)
{
    lay_out("a\n\nb\n\nc", 200, false);        // lines at 4, 25, 46
    CHECK(ui__md_first_frag_at(&lay, 0) == 0);
    CHECK(ui__md_first_frag_at(&lay, 17) == 0);
    CHECK(ui__md_first_frag_at(&lay, 18) == 1);
    CHECK(ui__md_first_frag_at(&lay, 30) == 1);
    CHECK(ui__md_first_frag_at(&lay, 59) == 2);
    CHECK(ui__md_first_frag_at(&lay, 60) == 3);
}

static void test_edges(void)
{
    // Narrower than a cell: one character per line.
    lay_out("abc de", 5, false);
    CHECK(lay.nfrags == 5 && lay.frags[4].y == 4 + 4 * CH);
    lay_out("- > ```\n  > abc\n  > ```\n\n| a | b |\n|-|-|\n| c | d |", 3, true);
    CHECK(lay.height > 0);
    ui_md_layout l;
    CHECK(ui__md_layout(&l, &doc, 0, CW, CH, NULL, NULL) == EINVAL);
    CHECK(ui__md_layout(&l, &doc, 100, 0, CH, NULL, NULL) == EINVAL);
    lay_out("", 200, false);
    CHECK(lay.height == 2 * PAD && lay.nfrags == 0 && lay.ndecos == 0);
    expect("---", 200, "");
    CHECK(count_decos(UI_MD_D_RULE) == 1 && deco(UI_MD_D_RULE, 0)->y == 4 + 7 && lay.height == 4 + 14 + 4);
    // Deep nesting stays inside the width.
    static char src[16384] = "";
    for (int i = 0; i < 100; i++) {
        for (int k = 0; k < i * 2; k++) strcat(src, " ");
        strcat(src, "- x\n");
    }
    lay_out(src, 300, false);
    CHECK(lay.nfrags == 200);
    for (int i = 0; i < lay.nfrags; i++) CHECK(lay.frags[i].x >= 0 && lay.frags[i].x < 300);
}

// ---- allocation failures ----

static int fail_after = -1;
static void *counting_realloc(void *p, size_t n)
{
    if (fail_after == 0) return NULL;
    if (fail_after > 0) fail_after--;
    return realloc(p, n);
}

static void test_enomem(void)
{
    const char *src = "# H\n\n- a [l](u) `c`\n  - b\n\n> q\n\n```\nx\n```\n\n| a | b |\n|-|-|\n| ![i](p) | d |\n";
    ui_md_doc d;
    assert(ui__md_parse(&d, src, strlen(src)) == 0);
    ui__md_realloc = counting_realloc;
    int ok_at = -1;
    for (int n = 0; n < 1000 && ok_at < 0; n++) {
        ui_md_layout l;
        fail_after = n;
        int e = ui__md_layout(&l, &d, 300, CW, CH, NULL, NULL);
        if (e == 0) ok_at = n;
        else CHECK(e == ENOMEM && l.frags == NULL && l.nfrags == 0 && l.gen == NULL);
        ui__md_layout_free(&l);
    }
    fail_after = -1;
    ui__md_realloc = realloc;
    CHECK(ok_at > 5);
    ui__md_free(&d);
}


// ---- form fields (14.3f) ----

static void lay_html(const char *html, int width)
{
    ui__md_layout_free(&lay);
    ui__md_free(&doc);
    assert(ui__html_parse(&doc, html, strlen(html), "utf-8", NULL) == 0);
    assert(ui__md_layout(&lay, &doc, width, CW, CH, NULL, NULL) == 0);
}

static void test_fields(void)
{
    // A text field: size cells wide, one row plus the border tall.
    lay_html("<input size=8>", 300);
    CHECK(lay.nfboxes == 1 && lay.fboxes[0].field == 0);
    CHECK(lay.fboxes[0].x == PAD && lay.fboxes[0].y == PAD);
    CHECK(lay.fboxes[0].w == 8 * CW && lay.fboxes[0].h == CH + 4);
    CHECK(lay.height == PAD + CH + 4 + PAD);                    // the line grew to the box
    lay_html("<input><input type=password size=3>", 400);       // default 20, side by side
    CHECK(lay.nfboxes == 2 && lay.fboxes[0].w == 20 * CW && lay.fboxes[1].w == 3 * CW);
    CHECK(lay.fboxes[1].x == PAD + 20 * CW && lay.fboxes[1].y == PAD);
    // Text on the line sits in the middle of the box's height.
    lay_html("ab <input size=5> cd", 300);
    CHECK(lay.fboxes[0].x == PAD + 3 * CW && lay.fboxes[0].y == PAD);
    CHECK(lay.nfrags == 2 && lay.frags[0].y == PAD + 2 && lay.frags[1].y == PAD + 2);
    CHECK(lay.frags[1].x == PAD + 8 * CW);                   // the space after the box, then "cd"
    CHECK(lay.height == PAD + CH + 4 + PAD);
    // Each kind's box.
    lay_html("<input type=checkbox><input type=radio>", 300);
    CHECK(lay.nfboxes == 2 && lay.fboxes[0].w == CW && lay.fboxes[0].h == CH);
    CHECK(lay.fboxes[1].x == PAD + CW && lay.height == PAD + CH + PAD);
    lay_html("<textarea></textarea>", 300);
    CHECK(lay.fboxes[0].w == 40 * CW && lay.fboxes[0].h == 4 * CH + 4);
    lay_html("<textarea rows=2 cols=10>x</textarea> after", 300);
    CHECK(lay.fboxes[0].w == 10 * CW && lay.fboxes[0].h == 2 * CH + 4);
    CHECK(lay.frags[0].y == PAD);                               // a tall box: text stays on top
    lay_html("<select><option>ab<option>abcdef</select>", 300);
    CHECK(lay.fboxes[0].w == (6 + 2) * CW);
    lay_html("<button>Go</button><input type=submit><input type=file>", 400);
    CHECK(lay.fboxes[0].w == 4 * CW && lay.fboxes[1].w == (6 + 2) * CW && lay.fboxes[2].w == 17 * CW);
    lay_html("a<input type=hidden name=h>b", 300);
    CHECK(lay.nfboxes == 0 && lay.nfrags == 1 && doc.nfields == 1);
    // A box wider than the line is cut to it.
    lay_html("<input size=50>", 100);
    CHECK(lay.fboxes[0].w == ((100 - 2 * PAD) / CW) * CW);
    // A field moves to the next line whole, never split.
    lay_html("aaaa <input size=10> end", PAD * 2 + 12 * CW);
    CHECK(lay.nfboxes == 1 && lay.fboxes[0].x == PAD && lay.fboxes[0].w == 10 * CW);
    CHECK(lay.fboxes[0].y == PAD + CH);
    // Stuck to a long word it still stays whole.
    lay_html("aaaaaaaa<input size=10>", PAD * 2 + 12 * CW);
    CHECK(lay.fboxes[0].w == 10 * CW && lay.fboxes[0].y == PAD + CH && lay.fboxes[0].x == PAD);
    // After a taller line the next one starts below it.
    lay_html("<input> a <br>second", 400);
    CHECK(lay.frags[1].y == PAD + CH + 4);
    // In a table cell.
    lay_html("<table><tr><td>x</td><td><input size=5></td></tr></table>", 300);
    CHECK(lay.nfboxes == 1 && lay.fboxes[0].w == 5 * CW && lay.fboxes[0].h == CH + 4);
    CHECK(lay.fboxes[0].x > PAD + 2 * CW);
    // Narrow table: a field is cut at the table's edge or hidden.
    lay_html("<table><tr><td><input size=30></td><td><input size=30></td></tr></table>", 120);
    CHECK(lay.nfboxes == 2);
    for (int i = 0; i < 2; i++) CHECK(lay.fboxes[i].w == 0 || lay.fboxes[i].x + lay.fboxes[i].w <= 120);
}

static void test_tab_order(void)
{
    lay_html("<a href=1>one</a> <input name=a> <a href=2>two</a> <input type=checkbox>", 400);
    CHECK(lay.ntabs == 4);
    CHECK(!lay.tabs[0].field && lay.tabs[0].idx == 0);
    CHECK(lay.tabs[1].field && lay.tabs[1].idx == 0);
    CHECK(!lay.tabs[2].field && lay.tabs[2].idx == 1);
    CHECK(lay.tabs[3].field && lay.tabs[3].idx == 1);
    // A link over two lines is one stop; a field between lines keeps its place.
    lay_html("<a href=1>aaaa bbbb cccc</a><input name=x><a href=2>z</a>", PAD * 2 + 10 * CW);
    CHECK(lay.nhits >= 2);
    CHECK(lay.ntabs == 3 && !lay.tabs[0].field && lay.tabs[0].idx == 0);
    CHECK(lay.tabs[1].field && !lay.tabs[2].field && lay.tabs[2].idx == 1);
    // In a table: row by row, cell by cell.
    lay_html("<table><tr><td>line<br>two <a href=1>a</a></td><td><input name=i></td></tr>"
             "<tr><td><input name=j></td><td><a href=2>b</a></td></tr></table>", 400);
    CHECK(lay.ntabs == 4 && !lay.tabs[0].field && lay.tabs[1].field && lay.tabs[1].idx == 0);
    CHECK(lay.tabs[2].field && lay.tabs[2].idx == 1 && !lay.tabs[3].field);
    // Markdown has no fields: only links.
    lay_out("[a](1) [b](2)", 300, false);
    CHECK(lay.nfboxes == 0 && lay.ntabs == 2 && !lay.tabs[0].field && lay.tabs[1].idx == 1);
}

static void test_fields_enomem(void)
{
    const char *src = "<form><a href=u>l</a> <input size=4> <select><option>a</select><textarea></textarea></form>";
    ui_md_doc d;
    assert(ui__html_parse(&d, src, strlen(src), NULL, NULL) == 0);
    ui__md_realloc = counting_realloc;
    int ok_at = -1;
    for (int n = 0; n < 1000 && ok_at < 0; n++) {
        ui_md_layout l;
        fail_after = n;
        int e = ui__md_layout(&l, &d, 300, CW, CH, NULL, NULL);
        if (e == 0) ok_at = n;
        else CHECK(e == ENOMEM && l.fboxes == NULL && l.tabs == NULL && l.nfboxes == 0);
        ui__md_layout_free(&l);
    }
    fail_after = -1;
    ui__md_realloc = realloc;
    CHECK(ok_at > 5);
    ui__md_free(&d);
}

static void test_utf8_n(void)
{
    CHECK(ui__utf8_count_n("", 0) == 0);
    CHECK(ui__utf8_count_n("abc", 3) == 3 && ui__utf8_count_n("abc", 2) == 2);
    CHECK(ui__utf8_count_n("a\xC3\xA9z", 4) == 3);               // 2-byte
    CHECK(ui__utf8_count_n("\xE2\x82\xAC", 3) == 1);            // 3-byte
    CHECK(ui__utf8_count_n("\xF0\x9F\x98\x80x", 5) == 2);      // 4-byte
    CHECK(ui__utf8_count_n("\xE2\x82\xAC", 2) == 1);            // a bound cuts a sequence: one
    CHECK(ui__utf8_step("\xE2\x82\xAC", 3) == 3 && ui__utf8_step("\xE2\x82\xAC", 2) == 2);
    CHECK(ui__utf8_step("a", 1) == 1 && ui__utf8_step("\xFF", 1) == 1);
}

int main(void)
{
    test_utf8_n();
    test_paragraphs();
    test_headings();
    test_code();
    test_lists();
    test_quotes();
    test_tables();
    test_hits();
    test_first_frag();
    test_edges();
    test_enomem();
    test_fields();
    test_tab_order();
    test_fields_enomem();
    ui__md_layout_free(&lay);
    ui__md_layout_free(&lay);
    ui__md_free(&doc);
    if (failures) {
        fprintf(stderr, "test_ui_md_layout: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_ui_md_layout: ok\n");
    return 0;
}
