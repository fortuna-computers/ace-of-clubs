// Host tests for the Gopher-to-Markdown converter (programs/wm/gopherwin/gopher_md.c,
// task 17.1b). The output goes through the Markdown view's own model
// (sdk/ui/view/view_markdown.c), so the checks are about what the view would show.
// Run with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gopher_md.h"
#include "view_internal.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

#define NBSP "\xC2\xA0"

static gopher_page_t *menu(const char *raw)
{
    gopher_page_t *p = gopher_page_parse(GOPHER_PARSE_MENU, raw, strlen(raw), 0);
    assert(p != NULL);
    return p;
}

// The model of a converted menu; the Markdown is kept in *md for messages.
static void model(const gopher_page_t *p, ui_view_model *d, char **md, int text)
{
    size_t n;
    *md = text ? gmd_text(p, &n) : gmd_menu(p, &n);
    assert(*md != NULL && strlen(*md) == n);
    assert(ui__view_parse_markdown(d, *md, n) == 0);
}

// All the text of a paragraph's runs, a hard break as "\n".
static void plain(const ui_view_model *d, char *out, size_t size)
{
    size_t n = 0;
    out[0] = '\0';
    for (int i = 0; i < d->nruns; i++) {
        const ui_view_run *r = &d->runs[i];
        if ((r->style & UI_VIEW_BREAK) && n + 1 < size)
            out[n++] = '\n';
        for (uint32_t k = 0; k < r->len && n + 1 < size; k++)
            out[n++] = d->text[r->off + k];
    }
    out[n] = '\0';
}

static int links_in_runs(const ui_view_model *d)
{
    int seen = 0;
    for (int i = 0; i < d->nruns; i++)
        if ((d->runs[i].style & UI_VIEW_LINK) && (i == 0 || d->runs[i - 1].link != d->runs[i].link))
            seen++;
    return seen;
}

static void test_menu_links(void)
{
    const char *raw =
        "iWelcome\t\t\t0\r\n"
        "1Docs\t/docs\th.org\t70\r\n"
        "0Readme\t/readme.txt\th.org\t70\r\n"
        "7Search\t/search\th.org\t70\r\n"
        "9Archive\t/a.zip\th.org\t70\r\n"
        "hSite\tURL:http://x.org/\th.org\t70\r\n"
        "8Login\t\tt.org\t23\r\n"
        ".\r\n";
    gopher_page_t *p = menu(raw);
    int selectable = 0;
    for (int i = 0; i < p->n; i++)
        selectable += gopher_selectable(p, i);
    ui_view_model d;
    char *md;
    model(p, &d, &md, 0);
    CHECK(d.nblocks == 1 && d.blocks[0].kind == UI_VIEW_PARA);
    CHECK(d.nlinks == selectable && selectable == 6);
    CHECK(links_in_runs(&d) == selectable);
    int li = 0;
    for (int i = 0; i < p->n; i++) {
        if (!gopher_selectable(p, i))
            continue;
        gopher_url_t u;
        char url[GOPHER_URL_MAX];
        gopher_line_url(p, i, &u);
        gopher_url_format(&u, url, sizeof url);
        // The destination holds no backslash (the URL is percent-encoded), so it
        // does not matter whether the view keeps or drops escapes in targets.
        CHECK(strcmp(d.links[li], url) == 0);
        li++;
    }
    char text[2048];
    plain(&d, text, sizeof text);
    CHECK(strstr(text, "Docs") != NULL);
    CHECK(strstr(text, "Readme") != NULL);
    // The type icons (17.1h2): one picture before each item's link, alt = label without brackets.
    CHECK(d.nimgs == selectable);
    CHECK(strcmp(d.imgs[0].src, "icon:dir") == 0 && strcmp(d.imgs[0].alt, "DIR") == 0);
    CHECK(strcmp(d.imgs[1].src, "icon:txt") == 0 && strcmp(d.imgs[1].alt, "TXT") == 0);
    CHECK(strcmp(d.imgs[2].src, "icon:search") == 0 && strcmp(d.imgs[2].alt, "?") == 0);
    CHECK(strcmp(d.imgs[3].src, "icon:bin") == 0);
    CHECK(strcmp(d.imgs[4].src, "icon:www") == 0);
    CHECK(strcmp(d.imgs[5].src, "icon:tel") == 0);
    CHECK(strstr(md, "![DIR](icon:dir) [Docs]") != NULL);
    CHECK(strstr(md, "![\\?](icon:search) [Search]") != NULL);
    CHECK(strstr(text, "Welcome") != NULL);
    ui__view_free(&d);
    free(md);
    gopher_page_free(p);
}

static void test_icon_types(void)
{
    // type, expected icon, expected alt; the non-selectable 3 and the odd types show an icon too
    static const struct { char type; const char *icon, *alt; } want[] = {
        { 'g', "icon:img", "IMG" }, { 'I', "icon:img", "IMG" }, { 'p', "icon:img", "?" },
        { '5', "icon:bin", "BIN" }, { 'd', "icon:bin", "BIN" }, { 'T', "icon:tel", "TEL" },
        { '2', "icon:cso", "CSO" }, { 's', "icon:snd", "SND" }, { '3', "icon:err", "ERR" },
        { 'Z', "icon:unknown", "Z" },
    };
    for (size_t k = 0; k < sizeof want / sizeof *want; k++) {
        char raw[64];
        snprintf(raw, sizeof raw, "%cItem\t/x\th.org\t70\r\n", want[k].type);
        gopher_page_t *p = menu(raw);
        ui_view_model d;
        char *md;
        model(p, &d, &md, 0);
        CHECK(d.nimgs == 1);
        if (d.nimgs == 1) {
            CHECK(strcmp(d.imgs[0].src, want[k].icon) == 0);
            if (strcmp(d.imgs[0].alt, want[k].alt) != 0 && want[k].type != 'p') {
                fprintf(stderr, "type %c: alt \"%s\"\n", want[k].type, d.imgs[0].alt);
                failures++;
            }
        }
        if (want[k].type == '3')
            CHECK(d.nlinks == 0);   // an error line is plain text after its icon
        ui__view_free(&d);
        free(md);
        gopher_page_free(p);
    }
    // A control byte as the type gives alt "?".
    gopher_page_t *p = menu("\x01Item\t/x\th.org\t70\r\n");
    ui_view_model d;
    char *md;
    model(p, &d, &md, 0);
    CHECK(d.nimgs == 1 && strcmp(d.imgs[0].src, "icon:unknown") == 0 && strcmp(d.imgs[0].alt, "?") == 0);
    ui__view_free(&d);
    free(md);
    gopher_page_free(p);
    // Server text that looks like an icon stays text.
    p = menu("iSee ![x](icon:dir) here\t\t\t0\r\n");
    model(p, &d, &md, 0);
    CHECK(d.nimgs == 0);
    ui__view_free(&d);
    free(md);
    gopher_page_free(p);
}

static void test_info_lines(void)
{
    gopher_page_t *p = menu("i  /\\_/\\  hi   there\t\t\t0\r\ni\t\t\t0\r\niplain text\t\t\t0\r\n");
    ui_view_model d;
    char *md;
    model(p, &d, &md, 0);
    CHECK(d.nblocks == 1);
    char text[512];
    plain(&d, text, sizeof text);
    // Three U+00A0 for the icon's width and its space, then the text: the leading spaces and
    // every space after the first of a run are U+00A0; a lone space stays.
    CHECK(strcmp(text, NBSP NBSP NBSP NBSP NBSP "/\\_/\\ " NBSP "hi " NBSP NBSP "there\n" NBSP
                       "\n" NBSP NBSP NBSP "plain text") == 0);
    int breaks = 0;
    for (int i = 0; i < d.nruns; i++)
        breaks += (d.runs[i].style & UI_VIEW_BREAK) != 0;
    CHECK(breaks == 2);                          // three lines, even with an empty one
    ui__view_free(&d);
    free(md);
    gopher_page_free(p);
}

static void test_markup_is_text(void)
{
    // Characters that would be markup at the start of a line or in the middle.
    const char *specials[] = {
        "# not a heading", "- not a list", "+ plus", "1. one", "> quote", "* star", "_u_ *e* **b**",
        "[a](b)", "![i](j)", "`code`", "<b>x</b>", "a | b", "~~s~~", "back\\slash", "&amp; &copy;",
        "---", "===", "```", "    four spaces", "x # y - z + w",
    };
    for (size_t k = 0; k < sizeof specials / sizeof *specials; k++) {
        char raw[256];
        // An info line after another one: also checks "---" and "===" (setext).
        snprintf(raw, sizeof raw, "ifirst\t\t\t0\r\ni%s\t\t\t0\r\n", specials[k]);
        gopher_page_t *p = menu(raw);
        ui_view_model d;
        char *md;
        model(p, &d, &md, 0);
        if (d.nblocks != 1 || d.blocks[0].kind != UI_VIEW_PARA || d.blocks[0].list || d.blocks[0].quote
            || d.nlinks != 0) {
            fprintf(stderr, "markup leaked for \"%s\":\n%s\n", specials[k], md);
            failures++;
        }
        for (int i = 0; i < d.nruns; i++)
            CHECK(d.runs[i].style == 0 || d.runs[i].style == UI_VIEW_BREAK);
        char text[512], want[512];
        plain(&d, text, sizeof text);
        // The expected text: three NBSP, then the original with its space runs as NBSP
        // after the first space of a run (the same rule, written out).
        char *w = want + sprintf(want, NBSP NBSP NBSP "first\n" NBSP NBSP NBSP);
        int prev = 1;   // a space right after the label padding is already "after a space"
        for (const char *s = specials[k]; *s; s++) {
            if (*s == ' ' && prev)
                w += sprintf(w, NBSP);
            else
                *w++ = *s;
            prev = *s == ' ';
        }
        *w = '\0';
        // md4c decodes entities only when they are not escaped; the escape keeps "&amp;" literal.
        if (strcmp(text, want) != 0) {
            fprintf(stderr, "text differs for \"%s\":\n got  %s\n want %s\n", specials[k], text, want);
            failures++;
        }
        ui__view_free(&d);
        free(md);
        gopher_page_free(p);
    }
}

static void test_selector_round_trip(void)
{
    gopher_page_t *p = menu("0A file\t/a b<c>(d)e\th.org\t7070\r\n");
    ui_view_model d;
    char *md;
    model(p, &d, &md, 0);
    CHECK(d.nlinks == 1);
    gopher_url_t u;
    const char *err;
    CHECK(gopher_url_parse(d.links[0], &u, &err) == 0);
    CHECK(strcmp(u.selector, "/a b<c>(d)e") == 0 && u.port == 7070 && strcmp(u.host, "h.org") == 0);
    ui__view_free(&d);
    free(md);
    gopher_page_free(p);
}

static void test_unlinked_lines(void)
{
    gopher_page_t *p = menu("3Not found\t\terror.host\t1\r\n2Phone book\t\th\t105\r\nZStrange\t\th\t70\r\n");
    ui_view_model d;
    char *md;
    model(p, &d, &md, 0);
    // gopher_selectable decides: the error line has no link; CSO and the unknown
    // type do (the library calls them selectable; the app says what opening one does).
    CHECK(d.nlinks == 2);
    char text[256];
    plain(&d, text, sizeof text);
    CHECK(strstr(text, "Not found") != NULL);
    CHECK(strstr(text, "Phone book") != NULL);
    CHECK(strstr(text, "Strange") != NULL);
    ui__view_free(&d);
    free(md);
    gopher_page_free(p);
}

static void test_text_page(void)
{
    const char *raw = "plain\r\n  indented ``` fence\r\n````\r\nend\r\n.\r\n";
    gopher_page_t *p = gopher_page_parse(GOPHER_PARSE_TEXT, raw, strlen(raw), 0);
    assert(p != NULL);
    ui_view_model d;
    char *md;
    model(p, &d, &md, 1);
    CHECK(d.nblocks == 1 && d.blocks[0].kind == UI_VIEW_CODEBLOCK);
    char text[256];
    plain(&d, text, sizeof text);
    CHECK(strcmp(text, "plain\n  indented ``` fence\n````\nend") == 0);
    CHECK(strncmp(md, "`````\n", 6) == 0);    // longest run is 4: fence of 5
    ui__view_free(&d);
    free(md);
    gopher_page_free(p);

    p = gopher_page_parse(GOPHER_PARSE_TEXT, "a\r\n", 3, 0);
    md = gmd_text(p, &(size_t){ 0 });
    CHECK(strncmp(md, "```\n", 4) == 0);      // at least three
    free(md);
    gopher_page_free(p);
}

static void test_notes(void)
{
    size_t n;
    gopher_page_t *p = menu("");
    char *md = gmd_menu(p, &n);
    CHECK(strcmp(md, "*(empty page)*\n") == 0 && n == strlen(md));
    free(md);
    gopher_page_free(p);

    p = gopher_page_parse(GOPHER_PARSE_TEXT, "", 0, 0);
    md = gmd_text(p, &n);
    CHECK(strcmp(md, "*(empty page)*\n") == 0);
    free(md);
    gopher_page_free(p);

    p = gopher_page_parse(GOPHER_PARSE_TEXT, "abc\r\n", 5, 1);
    md = gmd_text(p, &n);
    CHECK(strstr(md, "```\n\n*(cut at 1 MB)*\n") != NULL);
    ui_view_model d;
    assert(ui__view_parse_markdown(&d, md, n) == 0);
    CHECK(d.nblocks == 2 && d.blocks[1].kind == UI_VIEW_PARA);
    ui__view_free(&d);
    free(md);
    gopher_page_free(p);

    const char *raw = "iHi\t\t\t0\r\n";
    p = gopher_page_parse(GOPHER_PARSE_MENU, raw, strlen(raw), 1);
    md = gmd_menu(p, &n);
    assert(ui__view_parse_markdown(&d, md, n) == 0);
    CHECK(d.nblocks == 2);
    ui__view_free(&d);
    free(md);
    gopher_page_free(p);
}

static void test_utf8(void)
{
    size_t n = 99;
    errno = 7;
    CHECK(gmd_utf8("plain ascii", 11, &n) == NULL && errno == 0);
    errno = 7;
    CHECK(gmd_utf8("caf\xC3\xA9", 5, &n) == NULL && errno == 0);
    CHECK(gmd_utf8("", 0, &n) == NULL && errno == 0);
    char *s = gmd_utf8("caf\xE9", 4, &n);
    CHECK(s != NULL && n == 5 && strcmp(s, "caf\xC3\xA9") == 0);
    free(s);
    s = gmd_utf8("x\xC3", 2, &n);
    CHECK(s != NULL && n == 3 && strcmp(s, "x\xC3\x83") == 0);   // Ã
    free(s);
    CHECK((s = gmd_utf8("\xC0\x80", 2, &n)) != NULL);            // overlong: not UTF-8
    free(s);
    CHECK((s = gmd_utf8("\xED\xA0\x80", 3, &n)) != NULL);        // a surrogate
    free(s);
    CHECK(gmd_utf8("\xF0\x9F\x98\x80", 4, &n) == NULL && errno == 0);   // an emoji
}

static void test_image_page(void)
{
    static const char *const names[] = { "img.png", "a]b*c(d)", "x y", "image" };
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        size_t n;
        char *md = gmd_image(names[i], "gopher://h:70/I/a%20b.png", &n);
        ui_view_model d;
        CHECK(md != NULL && strlen(md) == n);
        CHECK(ui__view_parse_markdown(&d, md, n) == 0);
        CHECK(d.nimgs == 1);
        if (d.nimgs == 1) {
            CHECK(strcmp(d.imgs[0].src, "gopher://h:70/I/a%20b.png") == 0);
            CHECK(d.imgs[0].alt != NULL && strlen(d.imgs[0].alt) >= strlen(names[i]));
        }
        free(md);
    }
}

int main(void)
{
    test_image_page();
    test_menu_links();
    test_icon_types();
    test_info_lines();
    test_markup_is_text();
    test_selector_round_trip();
    test_unlinked_lines();
    test_text_page();
    test_notes();
    test_utf8();
    if (failures)
        fprintf(stderr, "%d failures\n", failures);
    else
        puts("test_gopher_md: ok");
    return failures != 0;
}
