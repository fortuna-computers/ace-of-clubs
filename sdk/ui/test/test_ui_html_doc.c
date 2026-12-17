// Host tests for HTML into the document model (sdk/ui/md/html_doc.c, task
// 14.3e). Run with `make test` in kernel/.
//
// dump() is test_ui_md_doc.c's: blocks joined by " | ", each "[>>][lN[t]][marker]KIND"
// followed by its runs as {flags:text} (b i c s a ^, L<n> link); H<level>#<anchor>,
// T<rows>x<cols><aligns> with each cell as "[...]".
#include <assert.h>
#include <errno.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "md_internal.h"

static void put_runs(char *out, const ui_md_doc *d, int first, int count)
{
    for (int i = first; i < first + count; i++) {
        const ui_md_run *r = &d->runs[i];
        char fl[32] = "";
        if (r->style & UI_MD_BOLD) strcat(fl, "b");
        if (r->style & UI_MD_ITALIC) strcat(fl, "i");
        if (r->style & UI_MD_CODE) strcat(fl, "c");
        if (r->style & UI_MD_STRIKE) strcat(fl, "s");
        if (r->style & UI_MD_ALT) strcat(fl, "a");
        if (r->style & UI_MD_BREAK) strcat(fl, "^");
        if (r->style & UI_MD_LINK) sprintf(fl + strlen(fl), "L%d", r->link);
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

static const char *dump(const ui_md_doc *d)
{
    static char out[4096];
    out[0] = 0;
    for (int i = 0; i < d->nblocks; i++) {
        const ui_md_block *b = &d->blocks[i];
        char one[64];
        if (i) strcat(out, " | ");
        for (int q = 0; q < b->quote; q++) strcat(out, ">");
        if (b->list) sprintf(out + strlen(out), "l%d%s", b->list, b->tight ? "t" : "");
        if (b->marker == UI_MD_BULLET) strcat(out, "*");
        if (b->marker == UI_MD_NUMBER) sprintf(out + strlen(out), "%d.", b->number);
        if (b->marker == UI_MD_TASK) strcat(out, "[ ]");
        if (b->marker == UI_MD_TASK_DONE) strcat(out, "[x]");
        switch (b->kind) {
        case UI_MD_PARA: strcat(out, "P"); break;
        case UI_MD_HEADING: assert(b->level >= 1 && b->level <= 6); strcat(out, "H"); break;
        case UI_MD_CODEBLOCK: strcat(out, "C"); break;
        case UI_MD_RULE: strcat(out, "R"); break;
        case UI_MD_TABLE: {
            const ui_md_table *t = &d->tables[b->table];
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
        if (b->kind == UI_MD_HEADING)
            for (int h = 0; h < d->nheadings; h++)
                if (d->headings[h].block == i) {
                    assert(d->headings[h].level == b->level);
                    sprintf(one, "%d#%s", b->level, d->headings[h].anchor);
                    strcat(out, one);
                }
        if (b->kind != UI_MD_TABLE) put_runs(out, d, b->first, b->count);
    }
    return out;
}


static int failures;

static void check(const char *src, const char *want)
{
    ui_md_doc d;
    assert(ui__html_parse(&d, src, strlen(src), "utf-8", NULL) == 0);
    const char *got = dump(&d);
    if (strcmp(got, want) != 0) {
        fprintf(stderr, "src:  %s\ngot:  %s\nwant: %s\n\n", src, got, want);
        failures++;
    }
    ui__md_free(&d);
}

static void links(const char *src, const char *want)
{
    ui_md_doc d;
    char out[256] = "";
    assert(ui__html_parse(&d, src, strlen(src), "utf-8", NULL) == 0);
    for (int i = 0; i < d.nlinks; i++) {
        if (i) strcat(out, ",");
        strcat(out, d.links[i]);
    }
    if (strcmp(out, want) != 0) {
        fprintf(stderr, "src:  %s\nlinks got:  %s\nwant: %s\n\n", src, out, want);
        failures++;
    }
    ui__md_free(&d);
}

static void test_text(void)
{
    ui_md_doc d;
    assert(ui__html_parse(&d, "", 0, NULL, NULL) == 0);
    assert(d.nblocks == 0 && d.nruns == 0 && d.title == NULL);
    ui__md_free(&d);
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
          "H1#hello-world{:Hello World} | H2#sec{:Two} | H3#hello-world-1{:Hello World}");
    check("<h1> <b>bold</b> title </h1>", "H1#bold-title{b:bold}{: title}");
    check("<h2></h2><h2> </h2>x", "P{:x}");
    check("<h1>a<h2>b</h2>", "H1#a{:a} | H2#b{:b}");
    check("<h4>x<br>y</h4>", "H4#xy{:x}{^:y}");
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
          "P{b:term} | l1tP{:text} | P{b:t2} | l1tP{:d2} | P{:after}");
}

static void test_links(void)
{
    check("<a href=\"x.html\">one</a> <a href=\"/y\">two</a>", "P{L0:one}{: }{L1:two}");
    check("<a name=top>anchor</a>", "P{:anchor}");
    links("<a href=\"x.html\">one</a><a href=\"  /y \">two</a>", "x.html,/y");
    check("<a href=a>1<a href=b>2</a>", "P{L0:1}{L1:2}");
    check("<a href=a>one<br>two</a>", "P{L0:one}{^L0:two}");
    check("<img src=\"/i/cat.png\" alt=\"A cat\">", "P{aL0:A cat}");
    check("<img src=\"/i/cat.png?x=1#y\">", "P{aL0:cat.png}");
    check("<img alt=\"x\"><img src=\"data:image/png;base64,AAAA\">", "P{a:x}{a:image}");
    check("<a href=\"p\"><img src=\"i.png\" alt=\"logo\"></a>", "P{aL0:logo}");
    links("<a href=\"p\"><img src=\"i.png\" alt=\"logo\"></a>", "p");
    check("<img src=\"p.gif\" width=1 height=1>t", "P{:t}");
    links("<img src=\"/i/cat.png\" alt=\"A cat\">", "/i/cat.png");
    check("<iframe src=\"f.html\"></iframe>", "P{L0:[frame]}");
    check("<noscript>no js</noscript>", "P{:no js}");
}

static void test_tables(void)
{
    check("<table><tr><th>A</th><th>B</th></tr><tr><td>1</td><td>2</td></tr></table>",
          "T2x2ll[{:A}][{:B}][{:1}][{:2}]");
    check("<table><tr><td>a<td>b<tr><td>c</table>x", "T2x2ll[{:a}][{:b}][{:c}][] | P{:x}");
    check("<table><tr><td align=right>n</td></tr></table>", "T1x1r[{:n}]");
    check("<table><tr><td>a<p>b</p><b>c</b></td></tr></table>", "T1x1l[{:a}{^:b}{b^:c}]");
    check("<table><tr><td><ul><li>x</li><li>y</li></ul></td></tr></table>",
          "T1x1l[{:\xE2\x80\xA2 x}{^:\xE2\x80\xA2 }{:y}]");
    check("<table><tr><td><table><tr><td>in</td></tr></table></td><td>z</td></tr></table>",
          "T1x2ll[{:in}][{:z}]");
    check("<table>  stray </table>x", "P{:x}");
    check("<table><tr><td><h2>H</h2></td></tr></table>", "T1x1l[{b:H}]");
    check("<table><tr><td> </td></tr></table>", "T1x1l[]");
    check("<ul><li><table><tr><td>t</td></tr></table></li></ul>", "l1t*T1x1l[{:t}]");
}

static void test_title_charset(void)
{
    ui_md_doc d;
    bool known;
    const char *h = "<html><head><title>  My\n page </title></head><body>x</body></html>";
    assert(ui__html_parse(&d, h, strlen(h), NULL, &known) == 0);
    assert(known && d.title && strcmp(d.title, "My page") == 0);
    assert(strcmp(dump(&d), "P{:x}") == 0);
    ui__md_free(&d);
    h = "<meta charset=windows-1252>\x93q\x94 \xE9";
    assert(ui__html_parse(&d, h, strlen(h), NULL, &known) == 0);
    assert(known && strcmp(dump(&d), "P{:\xE2\x80\x9Cq\xE2\x80\x9D \xC3\xA9}") == 0);
    ui__md_free(&d);
    h = "<META HTTP-EQUIV=\"Content-Type\" CONTENT=\"text/html; charset=ISO-8859-1\">\xE9";
    assert(ui__html_parse(&d, h, strlen(h), NULL, &known) == 0);
    assert(known && strcmp(dump(&d), "P{:\xC3\xA9}") == 0);
    ui__md_free(&d);
    // The caller's charset wins over the page's.
    h = "<meta charset=iso-8859-1>\xC3\xA9";
    assert(ui__html_parse(&d, h, strlen(h), "utf-8", &known) == 0);
    assert(known && strcmp(dump(&d), "P{:\xC3\xA9}") == 0);
    ui__md_free(&d);
    h = "<meta charset=shift_jis>ab";
    assert(ui__html_parse(&d, h, strlen(h), NULL, &known) == 0);
    assert(!known && strcmp(dump(&d), "P{:ab}") == 0);
    ui__md_free(&d);
    assert(ui__html_parse(&d, "x", 1, "koi8-r", &known) == 0 && !known);
    ui__md_free(&d);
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
        ui_md_doc w;
        assert(ui__html_parse(&w, html, len, NULL, NULL) == 0);
        ui__md_free(&w);
    }
    struct mallinfo2 before = mallinfo2();
    clock_t t0 = clock();
    ui_md_doc d;
    assert(ui__html_parse(&d, html, len, NULL, NULL) == 0);
    double ms = (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC;
    assert(d.nruns > 1000);
    ui__md_free(&d);
    free(html);
    struct mallinfo2 after = mallinfo2();
    fprintf(stderr, "1 MB page: %.0f ms, %zd bytes left\n", ms, (ssize_t)(after.uordblks - before.uordblks));
    // glibc's per-thread cache keeps freed chunks "in use": a few KB of noise, while a
    // leak of the document (~1 MB of runs) would be far beyond this.
    assert(after.uordblks < before.uordblks + 64 * 1024);
    assert(ms < 5000);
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
                    "<ul><li>q <a href=u>l</a></li></ul><pre>c</pre><img src=i alt=z>";
    extern void *(*ui__md_realloc)(void *, size_t);
    void *(*saved)(void *, size_t) = ui__md_realloc;
    ui__md_realloc = failing_realloc;
    for (fail_after = 0;; fail_after++) {
        alloc_count = 0;
        ui_md_doc d;
        int e = ui__html_parse(&d, h, strlen(h), "utf-8", NULL);
        if (e == 0) { ui__md_free(&d); break; }
        assert(e == ENOMEM && d.nblocks == 0 && d.text == NULL);
    }
    ui__md_realloc = saved;
    assert(fail_after > 5);
}

int main(void)
{
    test_text();
    test_headings();
    test_blocks();
    test_links();
    test_tables();
    test_title_charset();
    test_big();
    test_no_memory();
    if (failures) {
        fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    puts("test_ui_html_doc: ok");
    return 0;
}
