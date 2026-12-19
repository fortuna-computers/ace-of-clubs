// Host tests for the Markdown view's document model (sdk/ui/view/view_markdown.c,
// task 9.2.18a). Run with `make test` in kernel/.
//
// dump() renders a document in one line: blocks joined by " | ", each
// "[>>][lN[t]][marker]KIND" followed by its runs as {flags:text} (flags: b i c s
// a for the style bits, L<n> link, ^ hard break). KIND: P, H<level>#<anchor>, C,
// R, T<rows>x<cols><aligns>. A table cell is "[...]" around its runs. Markers:
// "*", "<n>.", "[ ]", "[x]"; "t" after the list depth means a tight list.
#include <assert.h>
#include <errno.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "view_internal.h"

static void put_runs(char *out, const ui_view_model *d, int first, int count)
{
    for (int i = first; i < first + count; i++) {
        const ui_view_run *r = &d->runs[i];
        char fl[32] = "";
        if (r->style & UI_VIEW_BOLD) strcat(fl, "b");
        if (r->style & UI_VIEW_ITALIC) strcat(fl, "i");
        if (r->style & UI_VIEW_CODE) strcat(fl, "c");
        if (r->style & UI_VIEW_STRIKE) strcat(fl, "s");
        if (r->style & UI_VIEW_ALT) strcat(fl, "a");
        if (r->style & UI_VIEW_BREAK) strcat(fl, "^");
        if (r->style & UI_VIEW_LINK) sprintf(fl + strlen(fl), "L%d", r->link);
        else assert(r->link == -1);
        strcat(out, "{");
        strcat(out, fl);
        strcat(out, ":");
        for (uint32_t k = 0; k < r->len; k++) {
            char ch = d->text[r->off + k];
            if (ch == '\n') strcat(out, "\\n");
            else if (ch == '\t') strcat(out, "\\t");
            else strncat(out, &ch, 1);
        }
        strcat(out, "}");
    }
}

static const char *dump(const ui_view_model *d)
{
    static char out[4096];
    out[0] = 0;
    for (int i = 0; i < d->nblocks; i++) {
        const ui_view_block *b = &d->blocks[i];
        char one[64];
        if (i) strcat(out, " | ");
        for (int q = 0; q < b->quote; q++) strcat(out, ">");
        if (b->list) sprintf(out + strlen(out), "l%d%s", b->list, b->tight ? "t" : "");
        if (b->marker == UI_VIEW_BULLET) strcat(out, "*");
        if (b->marker == UI_VIEW_NUMBER) sprintf(out + strlen(out), "%d.", b->number);
        if (b->marker == UI_VIEW_TASK) strcat(out, "[ ]");
        if (b->marker == UI_VIEW_TASK_DONE) strcat(out, "[x]");
        switch (b->kind) {
        case UI_VIEW_PARA: strcat(out, "P"); break;
        case UI_VIEW_HEADING: assert(b->level >= 1 && b->level <= 6); strcat(out, "H"); break;
        case UI_VIEW_CODEBLOCK: strcat(out, "C"); break;
        case UI_VIEW_RULE: strcat(out, "R"); break;
        case UI_VIEW_TABLE: {
            const ui_view_table *t = &d->tables[b->table];
            sprintf(one, "T%dx%d", t->rows, t->cols);
            strcat(out, one);
            for (int c = 0; c < t->cols; c++) strcat(out, t->align[c] == 1 ? "c" : t->align[c] == 2 ? "r" : "l");
            for (int r = 0; r < t->rows; r++)
                for (int c = 0; c < t->cols; c++) {
                    strcat(out, "[");
                    put_runs(out, d, t->cell_first[r * t->cols + c], t->cell_count[r * t->cols + c]);
                    strcat(out, "]");
                }
            break;
        }
        }
        if (b->kind == UI_VIEW_HEADING)
            for (int h = 0; h < d->nheadings; h++)
                if (d->headings[h].block == i) {
                    assert(d->headings[h].level == b->level);
                    sprintf(one, "%d#%s", b->level, d->headings[h].anchor);
                    strcat(out, one);
                }
        if (b->kind != UI_VIEW_TABLE) put_runs(out, d, b->first, b->count);
    }
    return out;
}

static int failures;

static void check(const char *src, const char *want)
{
    ui_view_model d;
    assert(ui__view_parse_markdown(&d, src, strlen(src)) == 0);
    const char *got = dump(&d);
    if (strcmp(got, want) != 0) {
        fprintf(stderr, "src:  %s\ngot:  %s\nwant: %s\n\n", src, got, want);
        failures++;
    }
    ui__view_free(&d);
}

static void test_blocks(void)
{
    ui_view_model d;
    assert(ui__view_parse_markdown(&d, "", 0) == 0);
    assert(d.nblocks == 0 && d.nheadings == 0 && d.nruns == 0);
    ui__view_free(&d);
    check("hello world", "P{:hello world}");
    check("one\ntwo\n\nthree", "P{:one two} | P{:three}");
    check("# a\n## b\n### c\n#### d\n##### e\n###### f",
          "H1#a{:a} | H2#b{:b} | H3#c{:c} | H4#d{:d} | H5#e{:e} | H6#f{:f}");
    // md4c itself turns a leading tab into spaces; a tab inside a line is kept.
    check("```\nint x;\n\tfoo\ta\n```", "C{c:int x;\\n    foo\\ta}");
    check("    indented\n    more\n", "C{c:indented\\nmore}");
    check("text\n\n---\n\nmore", "P{:text} | R | P{:more}");
    check("> quote", ">P{:quote}");
    check("> > nested", ">>P{:nested}");
    check("> a\n>\n> b", ">P{:a} | >P{:b}");
}

static void test_inline(void)
{
    check("**b**", "P{b:b}");
    check("*i*", "P{i:i}");
    check("***bi***", "P{bi:bi}");
    check("a *b* c", "P{:a }{i:b}{: c}");
    check("`c`", "P{c:c}");
    check("~~s~~", "P{s:s}");
    check("[t](u)", "P{L0:t}");
    check("[**b**](u)", "P{bL0:b}");
    check("![alt](x.png)", "P{a:alt}");
    check("[![alt](x.png)](u)", "P{aL0:alt}");
    check("https://x.org", "P{L0:https://x.org}");
    check("a  \nb", "P{:a}{^:b}");
    check("a\\\nb", "P{:a}{^:b}");
    check("[a](u) and [b](v)", "P{L0:a}{: and }{L1:b}");

    ui_view_model d;
    const char *s = "[t](u&amp;v) ![x](y) https://x.org";
    assert(ui__view_parse_markdown(&d, s, strlen(s)) == 0);
    assert(d.nlinks == 2);
    assert(strcmp(d.links[0], "u&v") == 0);
    assert(strcmp(d.links[1], "https://x.org") == 0);
    ui__view_free(&d);
    s = "[t](u)";
    assert(ui__view_parse_markdown(&d, s, strlen(s)) == 0 && d.nlinks == 1 && strcmp(d.links[0], "u") == 0);
    ui__view_free(&d);
    s = "![alt](x.png)";
    assert(ui__view_parse_markdown(&d, s, strlen(s)) == 0 && d.nlinks == 0);
    ui__view_free(&d);
}

static void test_images(void)
{
    ui_view_model d;
    const char *s = "a ![alt *x*](p&amp;q.png) b";
    assert(ui__view_parse_markdown(&d, s, strlen(s)) == 0);
    assert(d.nimgs == 1);
    const ui_view_img *g = &d.imgs[0];
    assert(g->block == 0 && g->link == -1);
    assert(strcmp(g->src, "p&q.png") == 0 && strcmp(g->alt, "alt x") == 0);
    assert(g->run_first == 1 && g->run_count == 2);   // "a ", then "alt " and "x"
    assert(d.runs[g->run_first].style & UI_VIEW_ALT);
    ui__view_free(&d);

    // A linked image, and two in one paragraph: their alt runs stay apart.
    check("[![alt](x.png)](u)", "P{aL0:alt}");
    check("![a](x)![b](y)", "P{a:a}{a:b}");
    s = "[![i](x.png)](u) ![a](p)![](q) t";
    assert(ui__view_parse_markdown(&d, s, strlen(s)) == 0);
    assert(d.nimgs == 3);
    assert(d.imgs[0].link == 0 && strcmp(d.imgs[0].src, "x.png") == 0);
    assert(d.imgs[1].link == -1 && d.imgs[1].run_count == 1 && strcmp(d.imgs[1].alt, "a") == 0);
    assert(strcmp(d.imgs[2].alt, "") == 0 && d.imgs[2].run_count == 0 && strcmp(d.imgs[2].src, "q") == 0);
    assert(d.imgs[2].run_first == d.imgs[1].run_first + 1);
    ui__view_free(&d);

    // Images in other blocks know theirs; one starting a tight list item opens its block.
    s = "# H ![h](h.png)\n\n- ![li](l.png)\n- x\n";
    assert(ui__view_parse_markdown(&d, s, strlen(s)) == 0);
    assert(d.nimgs == 2 && d.imgs[0].block == 0 && d.imgs[1].block == 1);
    assert(d.blocks[1].marker == UI_VIEW_BULLET);
    ui__view_free(&d);

    // An image in a table cell keeps alt only: it is not listed.
    s = "| a |\n|-|\n| ![i](p) |\n";
    assert(ui__view_parse_markdown(&d, s, strlen(s)) == 0);
    assert(d.nimgs == 0 && d.ntables == 1);
    ui__view_free(&d);
}

static void test_entities(void)
{
    check("&amp; &lt; &gt; &quot;", "P{:& < > \"}");
    check("&#65;&#x41;", "P{:AA}");
    check("&#0; &#xD800; &#1114112;", "P{:\xEF\xBF\xBD \xEF\xBF\xBD \xEF\xBF\xBD}");
    check("&bogus; &copy;", "P{:&bogus; \xC2\xA9}");
    check("&hellip;&mdash;", "P{:\xE2\x80\xA6\xE2\x80\x94}");
    check("&#x1F600;", "P{:\xF0\x9F\x98\x80}");
    check("&#;", "P{:&#;}");
}

static void test_html(void)
{
    check("a <b>x</b> c", "P{:a <b>x</b> c}");
    check("<div>\nhi\n</div>", "P{:<div> hi </div>}");
}

static void test_lists(void)
{
    check("- a\n- b", "l1t*P{:a} | l1t*P{:b}");
    check("- a\n  - b\n    - c", "l1t*P{:a} | l2t*P{:b} | l3t*P{:c}");
    check("3. a\n4. b\n5. c", "l1t3.P{:a} | l1t4.P{:b} | l1t5.P{:c}");
    check("- a\n\n- b", "l1*P{:a} | l1*P{:b}");
    check("- a\n\n  second\n- b", "l1*P{:a} | l1P{:second} | l1*P{:b}");
    check("- [ ] todo\n- [x] done", "l1t[ ]P{:todo} | l1t[x]P{:done}");
    check("-\n- b", "l1t*P | l1t*P{:b}");
    check("> - q", ">l1t*P{:q}");
    check("1. a\n   - b", "l1t1.P{:a} | l2t*P{:b}");
    check("- a\n\n  ```\n  x\n  ```", "l1*P{:a} | l1C{c:x}");
    // a tight item's text before a block of its own (review §6.3)
    check("- a\n  ```\n  x\n  ```\n- b", "l1t*P{:a} | l1tC{c:x} | l1t*P{:b}");
    check("- a\n  # h", "l1t*P{:a} | l1tH1#h{:h}");
    check("- a\n  ***", "l1t*P{:a} | l1tR");
}

static void test_tables(void)
{
    check("|a|b|\n|:--|--:|\n|1|2|", "T2x2lr[{:a}][{:b}][{:1}][{:2}]");
    check("|a|b|c|\n|:--|:-:|--:|\n|1|2|3|", "T2x3lcr[{:a}][{:b}][{:c}][{:1}][{:2}][{:3}]");
    check("|a|b|\n|-|-|\n|1|", "T2x2ll[{:a}][{:b}][{:1}][]");
    check("|a|b|\n|-|-|\n|1|2|3|", "T2x2ll[{:a}][{:b}][{:1}][{:2}]");
    check("|a|\n|-|\n|**x** y|", "T2x1l[{:a}][{b:x}{: y}]");
    check("|a|b|\n|-|-|", "T1x2ll[{:a}][{:b}]");
    check("before\n\n|a|\n|-|\n|1|\n\nafter", "P{:before} | T2x1l[{:a}][{:1}] | P{:after}");
}

static void test_headings(void)
{
    check("## Hello, World!", "H2#hello-world{:Hello, World!}");
    check("## A\xC3\xA7\xC3\xA3o", "H2#a\xC3\xA7\xC3\xA3o{:A\xC3\xA7\xC3\xA3o}");
    check("## Intro\n## Intro\n## Intro", "H2#intro{:Intro} | H2#intro-1{:Intro} | H2#intro-2{:Intro}");
    check("## `code` here", "H2#code-here{c:code}{: here}");
    check("# ![pic](p.png) x", "H1#pic-x{a:pic}{: x}");
    check("# Snake_case-1", "H1#snake_case-1{:Snake_case-1}");
    check("# !!!\n# !!!", "H1#{:!!!} | H1#-1{:!!!}");

    ui_view_model d;
    const char *s = "# **Bold** title\n\ntext\n\n## `x`";
    assert(ui__view_parse_markdown(&d, s, strlen(s)) == 0);
    assert(d.nheadings == 2);
    assert(d.headings[0].block == 0 && d.headings[0].level == 1);
    assert(strcmp(d.headings[0].text, "Bold title") == 0);
    assert(d.headings[1].block == 2 && strcmp(d.headings[1].text, "x") == 0);
    ui__view_free(&d);
}

static void test_merging(void)
{
    ui_view_model d;
    const char *s = "a\nb";
    assert(ui__view_parse_markdown(&d, s, strlen(s)) == 0);
    assert(d.nruns == 1 && strcmp(d.text, "a b") == 0);
    ui__view_free(&d);
    s = "a *b* c";
    assert(ui__view_parse_markdown(&d, s, strlen(s)) == 0 && d.nruns == 3);
    ui__view_free(&d);
}

static void test_utf8_passthrough(void)
{
    // Invalid UTF-8 is kept as is: the card draws its replacement character.
    ui_view_model d;
    const char s[] = "bad \xFF\xFE ok";
    assert(ui__view_parse_markdown(&d, s, sizeof s - 1) == 0);
    assert(d.nruns == 1 && d.runs[0].len == sizeof s - 1);
    ui__view_free(&d);
}

// ---- allocation failures ----

static int allocs, fail_at;

static void *failing_realloc(void *p, size_t n)
{
    if (fail_at >= 0 && allocs++ == fail_at) return NULL;
    return realloc(p, n);
}

static void test_enomem(void)
{
    const char *src = "# Title\n\ntext **b** [l](u) &amp; ![i *e*](p.png)\n\n- a\n- b\n\n|a|b|\n|-|-|\n|1|2|\n\n```\ncode\n```\n";
    ui_view_model d;
    assert(ui__view_parse_markdown(&d, src, strlen(src)) == 0);   // warm up: libc and md4c allocate once
    ui__view_free(&d);
    size_t before = mallinfo2().uordblks;     // no ASan on every host: count the heap instead
    ui__view_realloc = failing_realloc;
    int failed = 0;
    for (fail_at = 0;; fail_at++) {
        allocs = 0;
        int rc = ui__view_parse_markdown(&d, src, strlen(src));
        if (rc == 0) { ui__view_free(&d); break; }
        failed++;
        assert(rc == ENOMEM);
        assert(d.text == NULL && d.runs == NULL && d.blocks == NULL && d.tables == NULL
               && d.links == NULL && d.headings == NULL && d.nblocks == 0);
        assert(fail_at < 1000);
    }
    assert(failed > 10);
    assert(mallinfo2().uordblks == before);    // nothing leaked by any failed parse
    fail_at = -1;
    ui__view_realloc = realloc;
}

static void test_free_twice(void)
{
    ui_view_model d;
    assert(ui__view_parse_markdown(&d, "# x", 3) == 0);
    ui__view_free(&d);
    ui__view_free(&d);
    assert(d.nblocks == 0 && d.text == NULL);
}

int main(void)
{
    test_blocks();
    test_inline();
    test_images();
    test_entities();
    test_html();
    test_lists();
    test_tables();
    test_headings();
    test_merging();
    test_utf8_passthrough();
    test_enomem();
    test_free_twice();
    if (failures) {
        fprintf(stderr, "test_ui_view_doc: %d failed\n", failures);
        return 1;
    }
    puts("test_ui_view_doc: all passed");
    return 0;
}
