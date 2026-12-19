// Host tests for HTML into the document model (sdk/ui/view/view_html.c, task
// 17.3d). Run with `make test` in kernel/.
//
// dump() is test_ui_view_model.c's: blocks joined by " | ", each "[>>][lN[t]][marker]KIND"
// followed by its runs as {flags:text} (b i c s a ^, L<n> link); H<level>#<anchor>,
// T<rows>x<cols><aligns> with each cell as "[...]".
#include <assert.h>
#include <errno.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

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
        if (b->kind != UI_VIEW_TABLE && b->kind != UI_VIEW_CODEBLOCK && b->align) strcat(out, b->align == 1 ? "~c:" : "~r:");
        if (b->list) sprintf(out + strlen(out), "l%d%s", b->list, b->tight ? "t" : "");
        if (b->marker == UI_VIEW_BULLET) strcat(out, "*");
        if (b->marker == UI_VIEW_INDENT) strcat(out, "_");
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
            sprintf(one, "T%dx%d%s", t->rows, t->cols, t->head ? "h" : "");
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
    assert(ui__view_parse_html(&d, src, strlen(src), "utf-8", NULL) == 0);
    const char *got = dump(&d);
    if (strcmp(got, want) != 0) {
        fprintf(stderr, "src:  %s\ngot:  %s\nwant: %s\n\n", src, got, want);
        failures++;
    }
    ui__view_free(&d);
}

static void links(const char *src, const char *want)
{
    ui_view_model d;
    char out[256] = "";
    assert(ui__view_parse_html(&d, src, strlen(src), "utf-8", NULL) == 0);
    for (int i = 0; i < d.nlinks; i++) {
        if (i) strcat(out, ",");
        strcat(out, d.links[i]);
    }
    if (strcmp(out, want) != 0) {
        fprintf(stderr, "src:  %s\nlinks got:  %s\nwant: %s\n\n", src, out, want);
        failures++;
    }
    ui__view_free(&d);
}

static void test_text(void)
{
    ui_view_model d;
    assert(ui__view_parse_html(&d, "", 0, NULL, NULL) == 0);
    assert(d.nblocks == 0 && d.nruns == 0 && d.title == NULL);
    ui__view_free(&d);
    check("hello", "P{:hello}");
    check("  <p>  one \n\t two  </p>  <p>three</p> ", "P{:one two} | P{:three}");
    check("<div>a</div><div>b</div>", "P{:a} | P{:b}");
    check("a<br>b<br/>c", "P{:a}{^:b}{^:c}");
    check("<br>x<br>", "P{:x}");
    check("<p>a <b>b</b> <i>c</i><s>d</s><code>e</code></p>", "P{:a }{b:b}{: }{i:c}{s:d}{c:e}");
    check("<strong>x<em>y</em></strong>", "P{b:x}{bi:y}");
    check("<b>unclosed<p>next</p>", "P{b:unclosed} | P{b:next}");
    check("a&nbsp;&nbsp;b &amp; c", "P{:a b & c}");
    check("<p>x</p></p></b></zz>y", "P{:x} | P{:y}");
    check("<span>inline</span> <font>text</font>", "P{:inline text}");
    check("<script>var x = '<p>';</script>t<style>p{}</style>", "P{:t}");
}

static void test_headings(void)
{
    check("<h1>Hello World</h1><h2 id=\"sec\">Two</h2><h3>Hello World</h3>",
          "H1#{:Hello World} | H2#sec{:Two} | H3#{:Hello World}");
    check("<h1> <b>bold</b> title </h1>", "H1#{b:bold}{: title}");
    check("<h2></h2><h2> </h2>x", "P{:x}");
    check("<h1>a<h2>b</h2>", "H1#{:a} | H2#{:b}");
    check("<h4>x<br>y</h4>", "H4#{:x}{^:y}");
}

static void test_blocks(void)
{
    check("a<hr>b", "P{:a} | R | P{:b}");
    check("<pre>\nint x;\n\tfoo\n</pre>after", "C{c:int x;\\n\\tfoo} | P{:after}");
    check("<pre>a <b>b</b>\n<a href=\"u\">c</a></pre>", "C{c:a }{bc:b}{c:\\nc}");
    check("<pre></pre>x", "P{:x}");
    check("<blockquote>q<blockquote>r</blockquote>s</blockquote>", ">P{:q} | >>P{:r} | >P{:s}");
    check("<ul><li>a<li>b</ul>", "l1t*P{:a} | l1t*P{:b}");
    check("<ol start=3><li>x</li><li>y</li></ol>", "l1t3.P{:x} | l1t4.P{:y}");
    check("<ul><li>a<ul><li>b</li></ul></li><li>c</li></ul>",
          "l1t*P{:a} | l2t*P{:b} | l1t*P{:c}");
    check("<ul><li><ul><li>b</li></ul></li></ul>", "l1t*P | l2t*P{:b}");
    check("<ul><li><p>one</p><p>two</p></li></ul>", "l1*P{:one} | l1P{:two}");
    check("<ul><li></li></ul>", "l1t*P");
    check("<li>stray</li>", "P{:stray}");
    check("<blockquote><ul><li>a <a href=\"x\">link</a></li></ul></blockquote>",
          ">l1t*P{:a }{L0:link}");
    check("<dl><dt>term</dt><dd>text</dd><dt>t2<dd>d2</dl>after",
          "P{b:term} | l1t_P{:text} | P{b:t2} | l1t_P{:d2} | P{:after}");
}

static void test_links(void)
{
    check("<a href=\"x.html\">one</a> <a href=\"/y\">two</a>", "P{L0:one}{: }{L1:two}");
    check("<a name=top>anchor</a>", "P{:anchor}");
    links("<a href=\"x.html\">one</a><a href=\"  /y \">two</a>", "x.html,/y");
    check("<a href=a>1<a href=b>2</a>", "P{L0:1}{L1:2}");
    check("<a href=a>one<br>two</a>", "P{L0:one}{^L0:two}");
    check("<img src=\"/i/cat.png\" alt=\"A cat\">", "P{a:A cat}");
    check("<img src=\"/i/cat.png?x=1#y\">", "P{a:cat.png}");
    check("<img alt=\"x\"><img src=\"data:image/png;base64,AAAA\">", "P{a:x}{a:image}");
    check("<a href=\"p\"><img src=\"i.png\" alt=\"logo\"></a>", "P{aL0:logo}");
    links("<a href=\"p\"><img src=\"i.png\" alt=\"logo\"></a>", "p");
    check("<img src=\"p.gif\" width=1 height=1>t", "P{:t}");
    links("<img src=\"/i/cat.png\" alt=\"A cat\">", "");
    check("<iframe src=\"f.html\"></iframe>", "P{L0:[frame]}");
    check("<noscript>no js</noscript>", "P{:no js}");
}

static void test_tables(void)
{
    check("<table><tr><th>A</th><th>B</th></tr><tr><td>1</td><td>2</td></tr></table>",
          "T2x2hll[{:A}][{:B}][{:1}][{:2}]");
    check("<table><tr><td>a<td>b<tr><td>c</table>x", "T2x2ll[{:a}][{:b}][{:c}][] | P{:x}");
    check("<table><tr><td align=right>n<td>m<tr><td>1<td>2</table>", "T2x2rl[{:n}][{:m}][{:1}][{:2}]");
    check("<table><tr><td>a<p>b</p><b>c</b></td></tr></table>", "P{:a} | P{:b} | P{b:c}");
    check("<table><tr><td><ul><li>x</li><li>y</li></ul></td></tr></table>",
          "l1t*P{:x} | l1t*P{:y}");
    check("<table><tr><td><table><tr><td>in</td></tr></table></td><td>z</td></tr></table>",
          "P{:in} | P{:z}");
    check("<table>  stray </table>x", "P{:x}");
    check("<table><tr><td><h2>H</h2></td></tr></table>", "H2#{:H}");
    check("<table><tr><td> </td><td> </td></tr><tr><td></td><td> </td></tr></table>", "T2x2ll[][][][]");
    check("<table><tr><td> </td></tr></table>", "");
    check("<ul><li><table><tr><td>t</td></tr></table></li></ul>", "l1t*P{:t}");
}

static void test_title_charset(void)
{
    ui_view_model d;
    bool known;
    const char *h = "<html><head><title>  My\n page </title></head><body>x</body></html>";
    assert(ui__view_parse_html(&d, h, strlen(h), NULL, &known) == 0);
    assert(known && d.title && strcmp(d.title, "My page") == 0);
    assert(strcmp(dump(&d), "P{:x}") == 0);
    ui__view_free(&d);
    h = "<meta charset=windows-1252>\x93q\x94 \xE9";
    assert(ui__view_parse_html(&d, h, strlen(h), NULL, &known) == 0);
    assert(known && strcmp(dump(&d), "P{:\xE2\x80\x9Cq\xE2\x80\x9D \xC3\xA9}") == 0);
    ui__view_free(&d);
    h = "<META HTTP-EQUIV=\"Content-Type\" CONTENT=\"text/html; charset=ISO-8859-1\">\xE9";
    assert(ui__view_parse_html(&d, h, strlen(h), NULL, &known) == 0);
    assert(known && strcmp(dump(&d), "P{:\xC3\xA9}") == 0);
    ui__view_free(&d);
    // The caller's charset wins over the page's.
    h = "<meta charset=iso-8859-1>\xC3\xA9";
    assert(ui__view_parse_html(&d, h, strlen(h), "utf-8", &known) == 0);
    assert(known && strcmp(dump(&d), "P{:\xC3\xA9}") == 0);
    ui__view_free(&d);
    h = "<meta charset=shift_jis>ab";
    assert(ui__view_parse_html(&d, h, strlen(h), NULL, &known) == 0);
    assert(!known && strcmp(dump(&d), "P{:ab}") == 0);
    ui__view_free(&d);
    assert(ui__view_parse_html(&d, "x", 1, "koi8-r", &known) == 0 && !known);
    ui__view_free(&d);
}

static void test_big(void)
{
    size_t n = 1 << 20, cap = n + 256, len = 0;
    char *html = malloc(cap);
    assert(html);
    len += (size_t)sprintf(html, "<html><body><table>");
    while (len < n - 200)
        len += (size_t)sprintf(html + len, "<tr><td><a href=\"/p/%zu\">link %zu</a></td><td><b>x</b> y &amp; z</td></tr>"
                                           "<p>para <i>it</i> text<ul><li>a<li>b</ul>", len, len);
    memcpy(html + len, "</table></body></html>", 23);
    len += 22;
    for (int i = 0; i < 2; i++) {       // warm-ups: libc's own first allocations are not leaks
        ui_view_model w;
        assert(ui__view_parse_html(&w, html, len, NULL, NULL) == 0);
        ui__view_free(&w);
    }
    struct mallinfo2 before = mallinfo2();
    clock_t t0 = clock();
    ui_view_model d;
    assert(ui__view_parse_html(&d, html, len, NULL, NULL) == 0);
    double ms = (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC;
    assert(d.nruns > 1000);
    ui__view_free(&d);
    free(html);
    struct mallinfo2 after = mallinfo2();
    fprintf(stderr, "1 MB page: %.0f ms, %zd bytes left\n", ms, (ssize_t)(after.uordblks - before.uordblks));
    // glibc's per-thread cache keeps freed chunks "in use": a few KB of noise, while a
    // leak of the document (~1 MB of runs) would be far beyond this.
    assert(after.uordblks < before.uordblks + 64 * 1024);
    assert(ms < 5000);
}



static void anchors(const char *src, const char *want)
{
    ui_view_model d;
    char out[256] = "";
    assert(ui__view_parse_html(&d, src, strlen(src), "utf-8", NULL) == 0);
    for (int i = 0; i < d.nanchors; i++) {
        char one[96];
        sprintf(one, "%s%s@%d:%.1s", i ? "," : "", d.anchors[i].name, d.anchors[i].block,
                d.text + d.anchors[i].off);
        strcat(out, one);
    }
    if (strcmp(out, want) != 0) {
        fprintf(stderr, "src:  %s\nanchors got:  %s\nwant: %s\n\n", src, out, want);
        failures++;
    }
    ui__view_free(&d);
}

static void test_new(void)
{
    // display:none, hidden and <template> drop the subtree (nested same-name elements too).
    check("a<p style=\"color:red; DISPLAY : None\">no<b>x</b></p>b", "P{:ab}");
    check("<div>a<div hidden>no<div>in</div>still no</div>b</div>", "P{:ab}");
    check("<ul><li>a<li hidden>no<li>c</ul>", "l1t*P{:a} | l1t*P{:c}");
    check("a<template><p>t</p></template>b<img hidden src=x alt=no>c", "P{:abc}");
    check("<noscript>shown</noscript>", "P{:shown}");
    // Anchors: any id, <a name>, headings' id only.
    anchors("<h1 id=top>T</h1><span id=s>x</span><a name=n>y</a><p id=p>z</p>", "top@0:T,s@1:x,n@1:y,p@2:z");
    anchors("<h2>nothing</h2><p>t</p><div id=end></div>", "end@1:");
    check("<h2>Hello There</h2>", "H2#{:Hello There}");
    // Alignment: align=, <center> (nested restore), style text-align.
    check("<p align=center>a</p><p>b</p><div align=right>c</div>d", "~c:P{:a} | P{:b} | ~r:P{:c} | P{:d}");
    check("<center>a<div>b</div></center>c", "~c:P{:a} | ~c:P{:b} | P{:c}");
    check("<h1 style=\"text-align: right\">h</h1>", "~r:H1#{:h}");
    check("<p align=center>a<p>b", "~c:P{:a} | P{:b}");
    // Frames, objects and embeds.
    check("<embed src=e.swf><object data=o.bin></object>", "P{L0:[frame]}{L1:[frame]}");
    // dd is one list level in, no marker; dt is bold.
    check("<dl><dt>t<dd>d</dl>", "P{b:t} | l1t_P{:d}");
    // Images are listed (src as written) except in cells and for data: URIs.
    ui_view_model d;
    const char *h = "<p>x <img src=\"a/b.png\" alt=\"A b\"> y <a href=l><img src=c.gif></a></p>"
                    "<table><tr><td><img src=t.png alt=T><td>x<tr><td>y<td>z</table><img src=data:x alt=D>";
    assert(ui__view_parse_html(&d, h, strlen(h), "utf-8", NULL) == 0);
    assert(d.nimgs == 2);
    assert(strcmp(d.imgs[0].src, "a/b.png") == 0 && strcmp(d.imgs[0].alt, "A b") == 0 && d.imgs[0].link == -1);
    assert(d.imgs[0].block == 0 && d.imgs[0].run_count == 1 && (d.runs[d.imgs[0].run_first].style & UI_VIEW_ALT));
    assert(strcmp(d.imgs[1].src, "c.gif") == 0 && strcmp(d.imgs[1].alt, "c.gif") == 0 && d.imgs[1].link == 0);
    ui__view_free(&d);
    // Table heuristics (17.3d2): layout tables are plain blocks, data tables grids.
    check("<table><tr><td>a<td>b</table>", "P{:a} | P{:b}");                       // one row
    check("<table><tr><td>a<tr><td>b</table>", "P{:a} | P{:b}");                   // one column
    check("<table><tr><td><p>x</p><td>y<tr><td>z<td>w</table>", "P{:x} | P{:y} | P{:z} | P{:w}");
    check("<table><tr><td>a<td><div>b</div><tr><td>c<td>d</table>x", "P{:a} | P{:b} | P{:c} | P{:d} | P{:x}");
    check("<table><tr><td>a<td>b<tr><td>c<td>d</table>x", "T2x2ll[{:a}][{:b}][{:c}][{:d}] | P{:x}");
    check("<table><tr><td>a<br>b<td>c<tr><td>d<td>e</table>", "T2x2ll[{:a}{^:b}][{:c}][{:d}][{:e}]");
    // Nested layout tables, three deep: the heuristic runs again on each inner one.
    check("<table><tr><td><table><tr><td><table><tr><td>deep</td></tr></table></td></tr></table></td><td>side</td></tr></table>",
          "P{:deep} | P{:side}");
    check("<table><tr><td>L<td><table><tr><td>a<td>b<tr><td>c<td>d</table><tr><td>m<td>n</table>",
          "P{:L} | T2x2ll[{:a}][{:b}][{:c}][{:d}] | P{:m} | P{:n}");
    check("<table><tr></tr><tr></tr></table>x", "P{:x}");                          // empty rows make nothing
    check("<table><caption>Prices</caption><tr><th>a<th>b<tr><td>1<td>2</table>",
          "~c:P{:Prices} | T2x2hll[{:a}][{:b}][{:1}][{:2}]");
    check("<table><tr><td>a<td>b<tr><td>c<td>d", "T2x2ll[{:a}][{:b}][{:c}][{:d}]");   // unclosed at the end
    check("<h1>t<table><tr><td>a</td></tr></table></h1>", "H1#{:t}{:a}");           // inside a heading: just text
    // Colspan and the header flag.
    h = "<table><tr><th>a<th>b<th>c<tr><td colspan=2>x<td>y</table>";
    assert(ui__view_parse_html(&d, h, strlen(h), "utf-8", NULL) == 0);
    assert(d.tables[0].head && d.tables[0].cols == 3);
    assert(d.tables[0].span[3] == 2 && d.tables[0].span[4] == 0 && d.tables[0].span[5] == 1);
    ui__view_free(&d);
    h = "<table><tr><td colspan=9>x<td>y<tr><td>1<td>2</table>";
    assert(ui__view_parse_html(&d, h, strlen(h), "utf-8", NULL) == 0);
    assert(!d.tables[0].head && d.tables[0].cols == 10 && d.tables[0].span[0] == 9);
    ui__view_free(&d);
}

static size_t fail_after, alloc_count;
static void *failing_realloc(void *p, size_t n)
{
    if (n && ++alloc_count > fail_after) return NULL;
    return realloc(p, n);
}

static void test_no_memory(void)
{
    const char *h = "<title>t</title><h1 id=a>x</h1><table><tr><td>a</td></tr></table>"
                    "<ul><li>q <a href=u>l</a></li></ul><pre>c</pre><img src=i alt=z>"
                    "<div id=d align=center><a name=n>q</a><dl><dt>t<dd>u</dl></div>"
                    "<form action=a><input name=n><select><option>x<option>y</select><textarea>t</textarea><button>b</button></form>"
                    "<table><caption>c</caption><tr><td colspan=2>x</td></tr><tr><td>y<td>z</td></tr></table><table><tr><td><p>q</p></td></tr></table><p hidden>no</p>";
    void *(*saved)(void *, size_t) = ui__view_realloc;
    ui__view_realloc = failing_realloc;
    for (fail_after = 0;; fail_after++) {
        alloc_count = 0;
        ui_view_model d;
        int e = ui__view_parse_html(&d, h, strlen(h), "utf-8", NULL);
        if (e == 0) { ui__view_free(&d); break; }
        assert(e == ENOMEM && d.nblocks == 0 && d.text == NULL);
    }
    ui__view_realloc = saved;
    assert(fail_after > 5);
}

// ---- forms (14.3f) ----

#ifndef CHECK
#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)
#endif

static ui_view_model fd;

static void parse(const char *html)
{
    ui__view_free(&fd);
    int e_ = ui__view_parse_html(&fd, html, strlen(html), "utf-8", NULL);
    if (e_) fprintf(stderr, "parse error %d: %s\n", e_, html);
    assert(e_ == 0);
}

// The runs of block b: text, with "<f3>" for a field run.
static const char *flow(int b)
{
    static char out[512];
    out[0] = 0;
    const ui_view_block *bl = &fd.blocks[b];
    for (int i = bl->first; i < bl->first + bl->count; i++) {
        const ui_view_run *r = &fd.runs[i];
        if (r->style & UI_VIEW_FIELD) sprintf(out + strlen(out), "<f%d>", r->link);
        else strncat(out, fd.text + r->off, r->len);
    }
    return out;
}

static void test_forms(void)
{
    parse("<form action=/go method=POST><p>Name <input name=n value='a b' size=8 maxlength=5>"
          " <input type=password name=pw> <input type=hidden name=h value=7>"
          "<input type=checkbox name=c checked> <input type=radio name=r value=x disabled>"
          " <input type=submit value=Go name=s> <input type=reset> <input type=file name=f>"
          "<input type=image alt=Pic><input type=button value=B></form>");
    CHECK(fd.nforms == 1 && strcmp(fd.forms[0].action, "/go") == 0 && fd.forms[0].method == UI_VIEW_POST);
    CHECK(!fd.forms[0].multipart);
    CHECK(fd.nfields == 10);
    ui_view_field *f = fd.fields;
    CHECK(f[0].kind == UI_VIEW_F_TEXT && f[0].form == 0 && strcmp(f[0].name, "n") == 0);
    CHECK(strcmp(f[0].value, "a b") == 0 && f[0].size == 8 && f[0].maxlength == 5);
    CHECK(f[1].kind == UI_VIEW_F_PASSWORD && strcmp(f[1].value, "") == 0);
    CHECK(f[2].kind == UI_VIEW_F_HIDDEN && strcmp(f[2].value, "7") == 0);
    CHECK(f[3].kind == UI_VIEW_F_CHECK && f[3].checked && strcmp(f[3].value, "on") == 0);
    CHECK(f[4].kind == UI_VIEW_F_RADIO && f[4].disabled && !f[4].checked && strcmp(f[4].value, "x") == 0);
    CHECK(f[5].kind == UI_VIEW_F_SUBMIT && strcmp(f[5].label, "Go") == 0 && strcmp(f[5].name, "s") == 0);
    CHECK(f[6].kind == UI_VIEW_F_RESET && strcmp(f[6].label, "Reset") == 0);
    CHECK(f[7].kind == UI_VIEW_F_UNSUPPORTED);
    CHECK(f[8].kind == UI_VIEW_F_SUBMIT && strcmp(f[8].label, "Pic") == 0);
    CHECK(f[9].kind == UI_VIEW_F_BUTTON && strcmp(f[9].label, "B") == 0);
    // The hidden field has a record and no run; the others sit in the flow in order.
    CHECK(fd.nblocks == 1);
    CHECK(strcmp(flow(0), "Name <f0> <f1> <f3> <f4> <f5> <f6> <f7><f8><f9>") == 0);

    parse("<form enctype='Multipart/Form-Data'><input name=a></form><form><input name=b></form>"
          "<input name=out>");
    CHECK(fd.nforms == 2 && fd.forms[0].multipart && fd.forms[0].method == UI_VIEW_GET);
    CHECK(strcmp(fd.forms[0].action, "") == 0 && !fd.forms[1].multipart);
    CHECK(fd.fields[0].form == 0 && fd.fields[1].form == 1 && fd.fields[2].form == -1);
    CHECK(fd.nblocks == 3);                 // a form is a block: each input its own paragraph

    parse("<input type=text><input type=email><input type=number><input type=date>");
    CHECK(fd.nfields == 4);
    for (int i = 0; i < 4; i++) CHECK(fd.fields[i].kind == UI_VIEW_F_TEXT);
}

static void test_select_area_button(void)
{
    parse("<form><select name=s><optgroup label=g><option value=1>One<option selected>Two  words"
          "<option value=3>Three</option></optgroup></select>"
          "<select name=t><option>x<option>y</select></form>");
    CHECK(fd.nfields == 2 && fd.fields[0].kind == UI_VIEW_F_SELECT);
    ui_view_field *s = &fd.fields[0];
    CHECK(s->noptions == 3);
    CHECK(strcmp(s->options[0].label, "One") == 0 && strcmp(s->options[0].value, "1") == 0);
    CHECK(strcmp(s->options[1].label, "Two words") == 0 && strcmp(s->options[1].value, "Two words") == 0);
    CHECK(!s->options[0].selected && s->options[1].selected && !s->options[2].selected);
    ui_view_field *t = &fd.fields[1];     // no default: the first
    CHECK(t->noptions == 2 && t->options[0].selected && !t->options[1].selected);
    CHECK(strcmp(flow(0), "<f0>") == 0 || strcmp(flow(0), "<f0><f1>") == 0);   // options are not page text
    CHECK(fd.text == NULL || strstr(fd.text, "One") == NULL);

    parse("<select><option selected>a<option selected>b</select>");
    CHECK(!fd.fields[0].options[0].selected && fd.fields[0].options[1].selected);

    parse("<textarea name=t rows=3 cols=30>\nline1\r\n  <b>x</b> &amp; y</textarea>after");
    CHECK(fd.nfields == 1 && fd.fields[0].kind == UI_VIEW_F_TEXTAREA);
    CHECK(fd.fields[0].rows == 3 && fd.fields[0].cols == 30);
    CHECK(strcmp(fd.fields[0].value, "line1\n  <b>x</b> & y") == 0);
    CHECK(strcmp(flow(0), "<f0>after") == 0);

    parse("<form><button name=b value=v>  Send   it <b>now</b></button> text"
          "<button type=reset></button><button type=button>Plain</button></form>");
    CHECK(fd.nfields == 3);
    CHECK(fd.fields[0].kind == UI_VIEW_F_SUBMIT && strcmp(fd.fields[0].label, "Send it now") == 0);
    CHECK(strcmp(fd.fields[0].value, "v") == 0 && strcmp(fd.fields[0].name, "b") == 0);
    CHECK(fd.fields[1].kind == UI_VIEW_F_RESET && strcmp(fd.fields[1].label, "Reset") == 0);
    CHECK(fd.fields[2].kind == UI_VIEW_F_BUTTON && strcmp(fd.fields[2].label, "Plain") == 0);
    CHECK(strcmp(flow(0), "<f0> text<f1><f2>") == 0);

    // Unclosed elements end with the page; a field in <pre> keeps its record only.
    parse("<select><option>a<option>b");
    CHECK(fd.nfields == 1 && fd.fields[0].noptions == 2 && fd.fields[0].options[0].selected);
    parse("<button>go");
    CHECK(strcmp(fd.fields[0].label, "go") == 0);
    parse("<pre>x <input name=p> y</pre>");
    CHECK(fd.nfields == 1 && strcmp(fd.blocks[0].kind == UI_VIEW_CODEBLOCK ? flow(0) : "", "x  y") == 0);
    parse("<table><tr><td>a <input name=i></td></tr></table><input name=j>");
    CHECK(fd.nfields == 2 && fd.nblocks == 2);
    ui__view_free(&fd);
}

int main(void)
{
    test_text();
    test_headings();
    test_blocks();
    test_links();
    test_tables();
    test_title_charset();
    test_new();
    test_big();
    test_forms();
    test_select_area_button();
    test_no_memory();
    if (failures) {
        fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    puts("test_ui_html_doc: ok");
    return 0;
}
