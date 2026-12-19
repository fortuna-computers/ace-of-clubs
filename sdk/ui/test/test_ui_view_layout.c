// Host tests for the Markdown view's layout (sdk/ui/view/view_layout.c, task
// 9.2.18b). Run with `make test` in kernel/. Documents are built from Markdown
// with ui__view_parse_markdown; the cell is 7x14 and the page padding 4 unless said.
//
// frags() renders the fragments as "y x "text" flags" joined by "; ", flags
// being b i c s a d (bold, italic, code, strike, alt, dim), L<n> for a link
// and g for a generated text.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "view_internal.h"
#include "../ui_utf8.h"

#define CW 7
#define CH 14
#define PAD 4

static int failures;

#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static bool fancy_font(uint32_t cp, void *ctx) { (void)cp; (void)ctx; return true; }

static ui_view_model doc;
static ui_view_layout lay;

static const ui_view_isize *pic_sizes;    // for lay_out; NULL: no pictures

static void lay_out(const char *src, int width, bool fancy)
{
    ui__view_layout_free(&lay);
    ui__view_free(&doc);
    assert(ui__view_parse_markdown(&doc, src, strlen(src)) == 0);
    assert(ui__view_layout(&lay, &doc, pic_sizes, width, CW, CH, fancy ? fancy_font : NULL, NULL) == 0);
    for (int k = 1; k < lay.nfrags; k++)      // y order, then x
        assert(lay.frags[k - 1].y < lay.frags[k].y
               || (lay.frags[k - 1].y == lay.frags[k].y && lay.frags[k - 1].x < lay.frags[k].x));
}

static const char *frags(void)
{
    static char out[8192];
    out[0] = 0;
    for (int i = 0; i < lay.nfrags; i++) {
        const ui_view_frag *f = &lay.frags[i];
        const char *t = (f->gen ? lay.gen : doc.text) + f->off;
        char fl[32] = "";
        if (f->style & UI_VIEW_BOLD) strcat(fl, "b");
        if (f->style & UI_VIEW_ITALIC) strcat(fl, "i");
        if (f->style & UI_VIEW_CODE) strcat(fl, "c");
        if (f->style & UI_VIEW_STRIKE) strcat(fl, "s");
        if (f->style & UI_VIEW_ALT) strcat(fl, "a");
        if (f->style & UI_VIEW_DIM) strcat(fl, "d");
        assert(!(f->style & UI_VIEW_BREAK));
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

static const ui_view_deco *deco(int kind, int nth)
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

static void expect_pics(const char *src, const ui_view_isize *isz, const char *want)
{
    pic_sizes = isz;
    expect(src, 200, want);
    pic_sizes = NULL;
}

// 17.1h1: a picture no taller than a line sits in the text like a character.
static void test_inline_pictures(void)
{
    const ui_view_isize ic[] = { { 12, 12 } }, eq[] = { { 14, 14 } }, tall[] = { { 14, 15 } };
    // Between two words: on the line, 2 cells wide, centered; the text moves over.
    expect_pics("a ![p](x) b", ic, "4 4 \"a \"; 4 32 \" b\"");
    CHECK(lay.npics == 1 && lay.pics[0].x == 4 + 2 * CW && lay.pics[0].y == 4 + 1 && lay.pics[0].w == 12);
    CHECK(lay.img_y[0] == 4 && lay.height == 4 + CH + PAD);
    // h == ch is inline, h == ch + 1 a block.
    expect_pics("a ![p](x) b", eq, "4 4 \"a \"; 4 32 \" b\"");
    CHECK(lay.npics == 1 && lay.pics[0].y == 4);
    expect_pics("a ![p](x) b", tall, "4 4 \"a\"; 33 4 \"b\"");
    // Alone in a paragraph: one line of ch, not h.
    expect_pics("![p](x)", ic, "");
    CHECK(lay.npics == 1 && lay.height == 4 + CH + PAD);
    // A picture stays with the letters touching it and wraps at spaces.
    expect_pics("aaaa ![p](x)bb", ic, "4 4 \"aaaa \"; 4 53 \"bb\"");
    // Linked: one hit box over its cells.
    expect_pics("[![p](x)](u)", ic, "");
    CHECK(lay.nhits == 1 && lay.hits[0].x == 4 && lay.hits[0].y == 4 && lay.hits[0].w == 2 * CW
          && lay.hits[0].h == CH && lay.hits[0].link == 0);
}

static void test_inline_wrap(void)
{
    const ui_view_isize ic[] = { { 12, 12 } };
    pic_sizes = ic;
    // Width 60: the text area is 52 px, 7 cells.
    expect("abcd ![p](x)z", 60, "4 4 \"abcd\"; 18 18 \"z\"");
    CHECK(lay.npics == 1 && lay.pics[0].x == 4 && lay.pics[0].y == 19);
    expect("abcdef ![p](x)", 60, "4 4 \"abcdef\"");
    CHECK(lay.npics == 1 && lay.pics[0].y == 19 && lay.pics[0].x == 4);
    pic_sizes = NULL;
    // Wider than the line, not taller than ch: alone on its line, whole.
    const ui_view_isize wide[] = { { 100, 10 } };
    pic_sizes = wide;
    expect("ab ![p](x) cd", 60, "4 4 \"ab\"; 32 4 \"cd\"");
    CHECK(lay.npics == 1 && lay.pics[0].w == 100 && lay.pics[0].y == 4 + 14 + 2 && lay.img_y[0] == 18);
    pic_sizes = NULL;
}

static void test_pictures(void)
{
    const ui_view_isize one[] = { { 20, 30 } }, none[] = { { 0, 0 } };
    // A picture is lines of its own: the text breaks before and after it.
    expect_pics("a ![p](x) b", one, "4 4 \"a\"; 48 4 \"b\"");
    CHECK(lay.npics == 1 && lay.pics[0].x == 4 && lay.pics[0].y == 18 && lay.pics[0].w == 20
          && lay.pics[0].h == 30 && lay.pics[0].img == 0);
    CHECK(lay.img_y[0] == 18);
    CHECK(lay.height == 48 + CH + PAD);
    // Alone, its height is the page's.
    expect_pics("![p](x)", one, "");
    CHECK(lay.npics == 1 && lay.pics[0].y == 4 && lay.height == 4 + 30 + PAD);
    expect_pics("![p](x)\n\nnext", one, "41 4 \"next\"");   // gap ch/2 after the box
    // No size: "[alt]" as before; "[]" without alt.
    expect_pics("![pic](p.png) x", none, "4 4 \"[\" adg; 4 11 \"pic\" ad; 4 32 \"]\" adg; 4 39 \" x\"");
    CHECK(lay.npics == 0 && lay.img_y[0] == 4);
    expect("![](q)", 200, "4 4 \"[]\" adg");
    CHECK(lay.img_y[0] == 4);
    expect("![a](x)![b](y)", 200,
           "4 4 \"[\" adg; 4 11 \"a\" ad; 4 18 \"]\" adg; 4 25 \"[\" adg; 4 32 \"b\" ad; 4 39 \"]\" adg");
    // The first set, the second not.
    const ui_view_isize two[] = { { 10, 20 }, { 0, 0 } };
    expect_pics("![a](x)![b](y)", two, "24 4 \"[\" adg; 24 11 \"b\" ad; 24 18 \"]\" adg");
    CHECK(lay.img_y[0] == 4 && lay.img_y[1] == 24);
    // A linked picture is a link box; Tab order is document order.
    expect_pics("[t](v) [![p](x)](u)", one, "4 4 \"t\" L0");
    CHECK(lay.nhits == 2 && lay.hits[1].link == 1 && lay.hits[1].x == 4 && lay.hits[1].y == 18
          && lay.hits[1].w == 20 && lay.hits[1].h == 30);
    CHECK(ui__view_hit_at(&lay, 10, 40) == 1 && ui__view_hit_at(&lay, 30, 40) == -1);
    // Wider than the text: kept whole (the widget clips it).
    const ui_view_isize wide[] = { { 500, 20 } };
    expect_pics("![p](x)", wide, "");
    CHECK(lay.npics == 1 && lay.pics[0].w == 500);
    // In a list item: at the item's text left.
    expect_pics("- ![p](x)", one, "4 18 \"*\" g");
    CHECK(lay.npics == 1 && lay.pics[0].x == 4 + 4 * CW && lay.pics[0].y == 4);
}

static void test_headings(void)
{
    expect("# A\n## B\n### C\n#### D", 200,
           "4 4 \"A\" b; 29 4 \"B\" b; 53 4 \"C\" b; 74 4 \"D\" bd");
    CHECK(count_decos(UI_VIEW_D_RULE) == 2);
    const ui_view_deco *r1 = deco(UI_VIEW_D_RULE, 0), *r2 = deco(UI_VIEW_D_RULE, 1);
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
    // Width 300: (300 - 8 - 8) / 7 = 40 cells fit; a longer line scrolls (16.49), it never wraps.
    char src[200] = "```\n";
    for (int i = 0; i < 100; i++) strcat(src, "x");
    strcat(src, "\n```");
    lay_out(src, 300, false);
    CHECK(lay.nfrags == 1 && lay.frags[0].len == 100);
    CHECK(lay.frags[0].x == 8 && lay.frags[0].y == 8 && (lay.frags[0].style & UI_VIEW_CODE));
    CHECK(lay.nwides == 1 && lay.frags[0].wide == 0);
    const ui_view_wide *wd = &lay.wides[0];
    CHECK(wd->block == 0 && wd->x == 8 && wd->y == 8 && wd->w == 284 && wd->h == CH);
    CHECK(wd->content_w == 100 * CW && wd->bar_y == 8 + CH + 4);
    const ui_view_deco *box = deco(UI_VIEW_D_BOX, 0);
    CHECK(count_decos(UI_VIEW_D_BOX) == 1 && box->x == 4 && box->y == 4 && box->w == 292
          && box->h == CH + 8 + UI_VIEW_HBAR_H);
    CHECK(lay.height == 4 + CH + 8 + UI_VIEW_HBAR_H + 4);
    // A line that fits (even exactly): no bar, as before.
    lay_out("```\nabc\n```", 300, false);
    CHECK(lay.nwides == 0 && lay.frags[0].wide == -1);
    box = deco(UI_VIEW_D_BOX, 0);
    CHECK(box->h == CH + 8 && lay.height == 4 + CH + 8 + 4);
    memset(src, 0, sizeof src);
    strcpy(src, "```\n");
    for (int i = 0; i < 40; i++) strcat(src, "x");
    strcat(src, "\n```");
    lay_out(src, 300, false);
    CHECK(lay.nwides == 0);
    src[4 + 40] = 'x'; strcpy(src + 4 + 41, "\n```");
    lay_out(src, 300, false);
    CHECK(lay.nwides == 1 && lay.wides[0].content_w == 41 * CW);
    // Several lines, one long: the widest sets content_w; the box has all the lines.
    lay_out("```\nab\nabcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz\nc\n```", 300, false);
    CHECK(lay.nwides == 1 && lay.wides[0].content_w == 52 * CW && lay.wides[0].h == 3 * CH);
    CHECK(lay.nfrags == 3);
    // A tab past the edge goes on to the next stop (no clamp): col 38 -> 40 -> 44.
    {
        char t[200] = "```\n";
        for (int i = 0; i < 38; i++) strcat(t, "a");
        strcat(t, "\tb\t\tc\n```");
        lay_out(t, 300, false);
        CHECK(lay.nfrags == 3 && lay.frags[1].x == 8 + 40 * CW && lay.frags[2].x == 8 + 48 * CW);
        CHECK(lay.nwides == 1 && lay.wides[0].content_w == 49 * CW);
    }
    // In a list and in a quote: the text area follows the indent.
    lay_out("- a\n\n  ```\n  0123456789012345678901234567890123456789012345678901234567890123456789\n  ```", 300, false);
    CHECK(lay.nwides == 1 && lay.wides[0].x > 8 && lay.wides[0].x == lay.frags[lay.nfrags - 1].x);
    CHECK(lay.wides[0].x + lay.wides[0].w <= 300 - 4);
    lay_out("> ```\n> 0123456789012345678901234567890123456789012345678901234567890123456789\n> ```", 300, false);
    CHECK(lay.nwides == 1 && lay.wides[0].x > 8);
    // Two wide blocks, in order, each with its own block and frags; paragraphs around have none.
    lay_out("p\n\n```\n0123456789012345678901234567890123456789012345678901234567890123456789\n```\n\nq\n\n"
            "```\n9876543210987654321098765432109876543210987654321098765432109876543210\n```\n\nr", 300, false);
    CHECK(lay.nwides == 2 && lay.wides[0].block == 1 && lay.wides[1].block == 3);
    CHECK(lay.wides[0].y < lay.wides[1].y);
    int nw = 0, nn = 0;
    for (int i = 0; i < lay.nfrags; i++) { if (lay.frags[i].wide >= 0) nw++; else nn++; }
    CHECK(nw == 2 && nn == 3);
    CHECK(ui__view_frag_of(&lay, 0) == 0 && ui__view_frag_of(&lay, 1000000) == -1);
    // A tab at column 1 skips to column 4 (3 spaces); an empty line takes a line.
    expect("```\na\tb\n\nc\n```", 300, "8 8 \"a\" c; 8 36 \"b\" c; 36 8 \"c\" c");
    // Inline code: a background 1 px wider each side.
    expect("a `bc` d", 200, "4 4 \"a \"; 4 18 \"bc\" c; 4 32 \" d\"");
    box = deco(UI_VIEW_D_BOX, 0);
    CHECK(count_decos(UI_VIEW_D_BOX) == 1 && box->x == 17 && box->w == 16 && box->y == 4 && box->h == 14);    // A span with spaces stays on one line (16.40): it moves whole to the next.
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
    CHECK(count_decos(UI_VIEW_D_CHECK) == 1 && count_decos(UI_VIEW_D_CHECKED) == 1);
    const ui_view_deco *c = deco(UI_VIEW_D_CHECKED, 0);
    CHECK(c->x == 18 && c->y == 18 + 4 && c->w == 6 && c->h == 6);
    // A list after a paragraph has the block gap.
    expect("p\n\n- a", 300, "4 4 \"p\"; 25 18 \"*\" g; 25 32 \"a\"");
}

static void test_quotes(void)
{
    expect("> a\n>\n> b", 200, "4 14 \"a\"; 25 14 \"b\"");
    CHECK(count_decos(UI_VIEW_D_BAR) == 1);
    const ui_view_deco *bar = deco(UI_VIEW_D_BAR, 0);
    CHECK(bar->x == 4 && bar->w == 3 && bar->y == 4 && bar->h == 25 + 14 - 4);
    expect("> > n", 200, "4 24 \"n\"");
    CHECK(count_decos(UI_VIEW_D_BAR) == 2);
    CHECK(deco(UI_VIEW_D_BAR, 0)->x == 14 && deco(UI_VIEW_D_BAR, 1)->x == 4);
    expect("> a\n\nb", 200, "4 14 \"a\"; 25 4 \"b\"");
    CHECK(count_decos(UI_VIEW_D_BAR) == 1 && deco(UI_VIEW_D_BAR, 0)->h == 14);
}

static void test_tables(void)
{
    // Natural widths: "a"/"xxx" 3 cells, "bb"/"c" 2 (right-aligned). Column 0: x 4+1+4 = 9;
    // column 1: 9+21+4+1+4 = 39. Rows: y 4+1+2 = 7, then 7+14+2+1+2 = 26.
    lay_out("| a | bb |\n|---|---:|\n| xxx | c |", 400, false);
    CHECK(strcmp(frags(), "7 9 \"a\" b; 7 39 \"bb\" b; 26 9 \"xxx\"; 26 46 \"c\"") == 0);
    CHECK(count_decos(UI_VIEW_D_GRID) == 3 + 3);
    const ui_view_deco *g = deco(UI_VIEW_D_GRID, 0);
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
    CHECK(deco(UI_VIEW_D_GRID, 1)->y == 4 + 1 + 28 + 4);

    // Below the minimum (4 cells a column): laid out at the minimum and cut.
    lay_out("| aaaaaaaa | bbbbbbbb | cccccccc |\n|-|-|-|\n| x | y | z |", 80, false);
    for (int i = 0; i < lay.nfrags; i++) {
        int n = (int)lay.frags[i].len;
        CHECK(lay.frags[i].x + n * CW <= 80 - PAD);
    }
    for (int i = 0; i < lay.ndecos; i++) CHECK(lay.decos[i].x + lay.decos[i].w <= 80 - PAD);
    CHECK(count_decos(UI_VIEW_D_GRID) < 3 + 4);
    CHECK(strstr(frags(), "\"aaaa\" b") != NULL);
}

static void relayout(int width)
{
    ui__view_layout_free(&lay);
    assert(ui__view_layout(&lay, &doc, NULL, width, CW, CH, NULL, NULL) == 0);
}

// 17.3b: block alignment, anchors, table head flag and colspan (HTML's needs; Markdown never sets them).
static void test_model_additions(void)
{
    lay_out("ab", 200, false);
    doc.blocks[0].align = 1;
    relayout(200);
    CHECK(strcmp(frags(), "4 93 \"ab\"") == 0);
    doc.blocks[0].align = 2;
    relayout(200);
    CHECK(strcmp(frags(), "4 182 \"ab\"") == 0);
    lay_out("aaaa bbbb", 50, false);          // 6 cells a line
    doc.blocks[0].align = 1;
    relayout(50);
    CHECK(strcmp(frags(), "4 11 \"aaaa\"; 18 11 \"bbbb\"") == 0);
    doc.blocks[0].align = 2;
    relayout(50);
    CHECK(strcmp(frags(), "4 18 \"aaaa\"; 18 18 \"bbbb\"") == 0);

    // Anchors: the heading's slug is the first; one added mid-block scrolls to its line.
    lay_out("# Hi there\n\naaaa bbbb cccc", 50, false);
    CHECK(doc.nanchors == 1 && strcmp(doc.anchors[0].name, "hi-there") == 0 && doc.anchors[0].block == 0);
    CHECK(ui__view_y_of(&lay, doc.anchors[0].off) == lay.block_y[0]);
    uint32_t off = (uint32_t)(strstr(doc.text, "cccc") - doc.text);
    CHECK(ui__view_add_anchor(&doc, "mid", 1, off) == 0 && doc.nanchors == 2);
    CHECK(ui__view_y_of(&lay, doc.anchors[1].off) == lay.block_y[1] + 2 * CH);

    // Header flag: without it row 0 is not bold. Colspan: a cell over two columns.
    lay_out("| a | b |\n|-|-|\n| x | y |", 400, false);
    CHECK(strstr(frags(), "\"a\" b") != NULL);
    doc.tables[0].head = false;
    relayout(400);
    CHECK(strstr(frags(), " b") == NULL);

    lay_out("| a | b | c |\n|-|-|-|\n| xxxxxx | yyyyyyyyyyyyyyy | z |", 400, false);
    ui_view_table *t = &doc.tables[0];
    t->span[4] = 2; t->span[5] = 0; t->cell_count[5] = 0;
    relayout(400);
    // Column 2 widens to 13 cells (the cell needs 105 px, columns 1+2 gave 23).
    CHECK(strstr(frags(), "26 60 \"yyyyyyyyyyyyyyy\"") != NULL);
    CHECK(strstr(frags(), "\"z\"") == NULL);
    CHECK(count_decos(UI_VIEW_D_GRID) == 3 + 4);
    CHECK(deco(UI_VIEW_D_GRID, 0)->w == 168);
    // The line between columns 1 and 2 stops at the spanning row.
    int short_lines = 0;
    for (int i = 0; i < lay.ndecos; i++)
        if (lay.decos[i].kind == UI_VIEW_D_GRID && lay.decos[i].w == 1 && lay.decos[i].h < lay.height - 2 * PAD - 1)
            short_lines++;
    CHECK(short_lines == 1);
    // A span past the last column is clamped.
    t->span[4] = 9;
    relayout(400);
    CHECK(lay.nfrags > 0);
}

static void test_hits(void)
{
    lay_out("see [the link](u) now", 300, false);
    CHECK(lay.nhits == 1);
    CHECK(lay.hits[0].x == 4 + 4 * CW && lay.hits[0].y == 4 && lay.hits[0].w == 8 * CW && lay.hits[0].h == CH);
    CHECK(ui__view_hit_at(&lay, 4 + 4 * CW, 4) == 0);                 // left edge
    CHECK(ui__view_hit_at(&lay, 4 + 12 * CW - 1, 17) == 0);           // inside, bottom-right
    CHECK(ui__view_hit_at(&lay, 4 + 12 * CW, 4) == -1);               // right edge is out
    CHECK(ui__view_hit_at(&lay, 4 + 4 * CW - 1, 4) == -1);
    // Wrapped over two lines ("xxxxxx aa" / "bb cc"): two hits with the same
    // link; `code` inside is part of it.
    lay_out("xxxxxx [aa `bb` cc](u)", 78, false);
    CHECK(lay.nhits == 2 && lay.hits[0].link == 0 && lay.hits[1].link == 0);
    CHECK(lay.hits[0].y == 4 && lay.hits[0].x == 4 + 7 * CW && lay.hits[0].w == 2 * CW);
    CHECK(lay.hits[1].y == 18 && lay.hits[1].x == 4 && lay.hits[1].w == 5 * CW);
    CHECK(ui__view_hit_at(&lay, 50, 30) == -1);                       // past the second piece
    // Document order.
    lay_out("[a](1)\n\n| [b](2) |\n|-|\n| x |\n\n[c](3)", 300, false);
    CHECK(lay.nhits == 3 && lay.hits[0].link == 0 && lay.hits[1].link == 1 && lay.hits[2].link == 2);
    CHECK(lay.hits[0].y < lay.hits[1].y && lay.hits[1].y < lay.hits[2].y);
}

static void test_first_frag(void)
{
    lay_out("a\n\nb\n\nc", 200, false);        // lines at 4, 25, 46
    CHECK(ui__view_first_frag_at(&lay, 0) == 0);
    CHECK(ui__view_first_frag_at(&lay, 17) == 0);
    CHECK(ui__view_first_frag_at(&lay, 18) == 1);
    CHECK(ui__view_first_frag_at(&lay, 30) == 1);
    CHECK(ui__view_first_frag_at(&lay, 59) == 2);
    CHECK(ui__view_first_frag_at(&lay, 60) == 3);
}

static void test_edges(void)
{
    // Narrower than a cell: one character per line.
    lay_out("abc de", 5, false);
    CHECK(lay.nfrags == 5 && lay.frags[4].y == 4 + 4 * CH);
    lay_out("- > ```\n  > abc\n  > ```\n\n| a | b |\n|-|-|\n| c | d |", 3, true);
    CHECK(lay.height > 0);
    ui_view_layout l;
    CHECK(ui__view_layout(&l, &doc, NULL, 0, CW, CH, NULL, NULL) == EINVAL);
    CHECK(ui__view_layout(&l, &doc, NULL, 100, 0, CH, NULL, NULL) == EINVAL);
    lay_out("", 200, false);
    CHECK(lay.height == 2 * PAD && lay.nfrags == 0 && lay.ndecos == 0);
    expect("---", 200, "");
    CHECK(count_decos(UI_VIEW_D_RULE) == 1 && deco(UI_VIEW_D_RULE, 0)->y == 4 + 7 && lay.height == 4 + 14 + 4);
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
    ui_view_model d;
    assert(ui__view_parse_markdown(&d, src, strlen(src)) == 0);
    ui__view_realloc = counting_realloc;
    int ok_at = -1;
    for (int n = 0; n < 1000 && ok_at < 0; n++) {
        ui_view_layout l;
        fail_after = n;
        int e = ui__view_layout(&l, &d, NULL, 300, CW, CH, NULL, NULL);
        if (e == 0) ok_at = n;
        else CHECK(e == ENOMEM && l.frags == NULL && l.nfrags == 0 && l.gen == NULL);
        ui__view_layout_free(&l);
    }
    fail_after = -1;
    ui__view_realloc = realloc;
    CHECK(ok_at > 5);
    ui__view_free(&d);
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

// ---- form fields (14.3f) ----

static void lay_html(const char *html, int width)
{
    ui__view_layout_free(&lay);
    ui__view_free(&doc);
    assert(ui__view_parse_html(&doc, html, strlen(html), "utf-8", NULL) == 0);
    assert(ui__view_layout(&lay, &doc, NULL, width, CW, CH, NULL, NULL) == 0);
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
    lay_html("<table><tr><td>x</td><td>y</td></tr><tr><td>z</td><td><input size=5></td></tr></table>", 300);
    CHECK(lay.nfboxes == 1 && lay.fboxes[0].w == 5 * CW && lay.fboxes[0].h == CH + 4);
    CHECK(lay.fboxes[0].x > PAD + 2 * CW);
    // Narrow table: a field is cut at the table's edge or hidden.
    lay_html("<table><tr><td><input size=30></td><td><input size=30></td></tr>"
             "<tr><td>a</td><td>b</td></tr></table>", 120);
    CHECK(lay.nfboxes == 2);
    for (int i = 0; i < 2; i++) CHECK(lay.fboxes[i].w == 0 || lay.fboxes[i].x + lay.fboxes[i].w <= 120);
    // A one-row table is laid out as plain blocks: the field is in an ordinary block.
    lay_html("<table><tr><td>x</td><td><input size=5></td></tr></table>", 300);
    CHECK(lay.nfboxes == 1 && lay.fboxes[0].x == PAD && lay.fboxes[0].w == 5 * CW);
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
    ui_view_model d;
    assert(ui__view_parse_html(&d, src, strlen(src), NULL, NULL) == 0);
    ui__view_realloc = counting_realloc;
    int ok_at = -1;
    for (int n = 0; n < 1000 && ok_at < 0; n++) {
        ui_view_layout l;
        fail_after = n;
        int e = ui__view_layout(&l, &d, NULL, 300, CW, CH, NULL, NULL);
        if (e == 0) ok_at = n;
        else CHECK(e == ENOMEM && l.fboxes == NULL && l.tabs == NULL && l.nfboxes == 0);
        ui__view_layout_free(&l);
    }
    fail_after = -1;
    ui__view_realloc = realloc;
    CHECK(ok_at > 5);
    ui__view_free(&d);
}

int main(void)
{
    test_utf8_n();
    test_paragraphs();
    test_pictures();
    test_inline_pictures();
    test_inline_wrap();
    test_headings();
    test_code();
    test_lists();
    test_quotes();
    test_tables();
    test_model_additions();
    test_hits();
    test_first_frag();
    test_edges();
    test_enomem();
    test_fields();
    test_tab_order();
    test_fields_enomem();
    ui__view_layout_free(&lay);
    ui__view_layout_free(&lay);
    ui__view_free(&doc);
    if (failures) {
        fprintf(stderr, "test_ui_view_layout: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_ui_view_layout: ok\n");
    return 0;
}
