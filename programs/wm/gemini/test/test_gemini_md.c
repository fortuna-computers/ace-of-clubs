// Host tests for the Gemtext-to-Markdown converter (programs/wm/gemini/gemini_md.c, task
// 17.19c1). The output goes through the Markdown view's own model (sdk/ui/view/view_markdown.c),
// so the checks are about what the view would show. Run with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gemini_md.h"
#include "view_internal.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static gemini_url_t base;

// The model of a converted body; the Markdown is kept in *md for messages.
static void model(const char *body, ui_view_model *d, char **md)
{
    size_t n;
    *md = gmd_page(body, strlen(body), &base, &n);
    assert(*md != NULL && strlen(*md) == n);
    assert(ui__view_parse_markdown(d, *md, n) == 0);
}

// All the text of the runs, a hard break as "\n".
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

static void test_every_kind(void)
{
    ui_view_model d;
    char *md, text[2048];
    model("# Big\n## Medium\n### Small\nplain *text*\n\n* one\n* two\n> quoted\n> again\n=> /next Next page\n"
          "```alt\npre  line\n  indented\n```\nafter\n", &d, &md);
    plain(&d, text, sizeof text);
    CHECK(d.nblocks >= 8);
    CHECK(d.blocks[0].kind == UI_VIEW_HEADING && d.blocks[0].level == 1);
    CHECK(d.blocks[1].kind == UI_VIEW_HEADING && d.blocks[1].level == 2);
    CHECK(d.blocks[2].kind == UI_VIEW_HEADING && d.blocks[2].level == 3);
    CHECK(strstr(text, "plain *text*") != NULL);   // markup characters are text
    CHECK(strstr(text, "one") != NULL && strstr(text, "two") != NULL);
    int bullets = 0, quoted = 0, code = 0;
    for (int i = 0; i < d.nblocks; i++) {
        bullets += d.blocks[i].marker == UI_VIEW_BULLET;
        quoted += d.blocks[i].quote > 0;
        code += d.blocks[i].kind == UI_VIEW_CODEBLOCK;
    }
    CHECK(bullets == 2);
    CHECK(quoted == 2);
    CHECK(code == 1);
    CHECK(strstr(text, "pre  line") != NULL && strstr(text, "  indented") != NULL);
    CHECK(strstr(text, "alt") == NULL);   // the alt text is dropped
    CHECK(strstr(text, "after") != NULL);
    CHECK(d.nlinks == 1 && strcmp(d.links[0], "gemini://h.org/next") == 0);
    ui__view_free(&d);
    free(md);
}

static void test_links(void)
{
    ui_view_model d;
    char *md, text[2048];
    model("=> a.gmi\n=> gemini://x.org/y A *star*\n=> https://w.org/ Web\n=> /with%20space Spaced\n"
          "=> mailto:me@x.org Mail\n", &d, &md);
    plain(&d, text, sizeof text);
    CHECK(d.nlinks == 5);
    CHECK(strcmp(d.links[0], "gemini://h.org/dir/a.gmi") == 0);
    CHECK(strstr(text, "gemini://h.org/dir/a.gmi") != NULL);   // no text: the URL is shown
    CHECK(strcmp(d.links[1], "gemini://x.org/y") == 0);
    CHECK(strstr(text, "A *star*") != NULL);
    CHECK(strcmp(d.links[2], "https://w.org/") == 0);
    CHECK(strstr(text, "Web (https)") != NULL);
    CHECK(strcmp(d.links[3], "gemini://h.org/with%20space") == 0);
    CHECK(strstr(text, "Mail (mailto)") != NULL);
    CHECK(strstr(text, "A *star* (") == NULL);    // gemini links get no scheme label
    ui__view_free(&d);
    free(md);

    // A space or a '>' in a destination cannot end the link early.
    model("=> http://w.org/a>b c\n", &d, &md);
    CHECK(d.nlinks == 1 && strstr(d.links[0], "a%3Eb") != NULL);
    ui__view_free(&d);
    free(md);
}

static void test_escapes(void)
{
    ui_view_model d;
    char *md, text[1024];
    model("a_b_ *c* [d](e) `f` #g\n1. not a list\n- not\n", &d, &md);
    plain(&d, text, sizeof text);
    CHECK(strstr(text, "a_b_ *c* [d](e) `f` #g") != NULL);
    CHECK(strstr(text, "1. not a list") != NULL);
    CHECK(d.nlinks == 0 && d.nimgs == 0);
    int lists = 0;
    for (int i = 0; i < d.nblocks; i++)
        lists += d.blocks[i].marker != 0;
    CHECK(lists == 0);   // gemtext items start with "* ": "1. x" and "- x" are plain text
    ui__view_free(&d);
    free(md);
}

static void test_pre_with_fence_inside(void)
{
    ui_view_model d;
    char *md, text[1024];
    // The second fence line closes the block (any line starting with ``` toggles): two blocks.
    model("```\nfirst ``` line\n````\nsecond\n```\nafter\n```\n", &d, &md);
    plain(&d, text, sizeof text);
    int code = 0;
    for (int i = 0; i < d.nblocks; i++)
        code += d.blocks[i].kind == UI_VIEW_CODEBLOCK;
    CHECK(code == 2);
    CHECK(strstr(text, "first ``` line") != NULL);
    CHECK(strstr(text, "second") != NULL);
    CHECK(strstr(text, "after") != NULL);
    ui__view_free(&d);
    free(md);
}

static void test_latin1_and_blank(void)
{
    ui_view_model d;
    char *md, text[512];
    model("caf\xE9\n\nnext\n", &d, &md);   // invalid UTF-8: read as Latin-1
    plain(&d, text, sizeof text);
    CHECK(strstr(text, "caf\xC3\xA9") != NULL);
    CHECK(d.nblocks == 3);                  // the blank line is a paragraph of its own
    ui__view_free(&d);
    free(md);

    model("caf\xC3\xA9\n", &d, &md);        // valid UTF-8 stays
    plain(&d, text, sizeof text);
    CHECK(strstr(text, "caf\xC3\xA9") != NULL);
    ui__view_free(&d);
    free(md);
}

static void test_empty(void)
{
    ui_view_model d;
    char *md, text[128];
    model("", &d, &md);
    plain(&d, text, sizeof text);
    CHECK(strstr(text, "empty page") != NULL);
    ui__view_free(&d);
    free(md);
}

static void test_plain_and_error(void)
{
    size_t n;
    ui_view_model d;
    char text[1024];
    char *md = gmd_plain("line 1\nwith ``` ticks\n", 22, &n);
    assert(md != NULL && ui__view_parse_markdown(&d, md, n) == 0);
    plain(&d, text, sizeof text);
    CHECK(d.nblocks == 1 && d.blocks[0].kind == UI_VIEW_CODEBLOCK);
    CHECK(strstr(text, "with ``` ticks") != NULL);
    ui__view_free(&d);
    free(md);

    md = gmd_error(51, "No such page_here", "gemini://h.org/x", &n);
    assert(md != NULL && ui__view_parse_markdown(&d, md, n) == 0);
    plain(&d, text, sizeof text);
    CHECK(d.blocks[0].kind == UI_VIEW_HEADING);
    CHECK(strstr(text, "51 Not found") != NULL);
    CHECK(strstr(text, "No such page_here") != NULL);
    CHECK(strstr(text, "gemini://h.org/x") != NULL);
    CHECK(strstr(text, "Client certificates") == NULL);
    ui__view_free(&d);
    free(md);

    md = gmd_error(60, "", "gemini://h.org/", &n);
    assert(md != NULL && ui__view_parse_markdown(&d, md, n) == 0);
    plain(&d, text, sizeof text);
    CHECK(strstr(text, "Client certificates are not supported") != NULL);
    ui__view_free(&d);
    free(md);

    md = gmd_notice("Certificate changed", "It is not the saved one.", "gemini://h.org/", &n);
    assert(md != NULL && ui__view_parse_markdown(&d, md, n) == 0);
    plain(&d, text, sizeof text);
    CHECK(strstr(text, "Certificate changed") != NULL && strstr(text, "not the saved one") != NULL);
    ui__view_free(&d);
    free(md);
}

static void test_image(void)
{
    static const char *names[] = { "xkcd.png", "a_b*c[1].jpg", "two  spaces.gif" };
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        size_t n;
        char *md = gmd_image(names[i], "gemini://gemi.dev/x kcd/a b.png", &n);
        ui_view_model d;
        CHECK(md != NULL && strlen(md) == n);
        CHECK(ui__view_parse_markdown(&d, md, n) == 0);
        CHECK(d.nimgs == 1);
        if (d.nimgs == 1) {
            CHECK(strcmp(d.imgs[0].src, "gemini://gemi.dev/x%20kcd/a%20b.png") == 0);
            CHECK(d.imgs[0].alt != NULL && strlen(d.imgs[0].alt) >= strlen(names[i]));
        }
        ui__view_free(&d);
        free(md);
    }
}

static void test_title(void)
{
    char t[64];
    const char *a = "intro\n\n```\n# not\n```\n\n## A \\* star\n\n# Later\n";
    CHECK(gmd_title(a, strlen(a), t, sizeof t) && strcmp(t, "A * star") == 0);
    const char *b = "no heading\n\n####### x\n";
    CHECK(!gmd_title(b, strlen(b), t, sizeof t) && t[0] == '\0');
    const char *c = "# Long heading here\n";
    CHECK(gmd_title(c, strlen(c), t, 5) && strcmp(t, "Long") == 0);
}

int main(void)
{
    const char *why;
    assert(gemini_url_parse("gemini://h.org/dir/page.gmi", &base, &why) == 0);
    test_every_kind();
    test_links();
    test_escapes();
    test_pre_with_fence_inside();
    test_latin1_and_blank();
    test_empty();
    test_plain_and_error();
    test_image();
    test_title();
    if (failures)
        fprintf(stderr, "%d failures\n", failures);
    else
        puts("test_gemini_md: ok");
    return failures != 0;
}
