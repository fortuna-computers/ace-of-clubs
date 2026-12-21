// Host tests for the HTML tokenizer (sdk/ui/view/html_tok.c, task 14.3d). Run with
// `make test` in kernel/. Tokens are written as one string: `<name a=v b=w/>`
// for a start tag (`/` before `>` when self-closing), `</name>` for an end tag
// and `[text]` for text, so a case is "input" -> "expected".
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "html_tok.h"

static int failures;

#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

typedef struct { char buf[8192]; size_t n; int stop_after; int count; } out_t;

static void put(out_t *o, const char *s)
{
    size_t l = strlen(s);
    if (o->n + l < sizeof o->buf) { memcpy(o->buf + o->n, s, l); o->n += l; o->buf[o->n] = 0; }
}

static int on_token(void *ctx, const ui__html_token *t)
{
    out_t *o = ctx;
    if (t->kind == UI__HTML_TEXT) {
        CHECK(t->len == strlen(t->text) && t->len > 0);
        put(o, "["); put(o, t->text); put(o, "]");
    } else if (t->kind == UI__HTML_END) {
        put(o, "</"); put(o, t->name); put(o, ">");
    } else {
        put(o, "<"); put(o, t->name);
        for (int i = 0; i < t->nattrs; i++) {
            put(o, " "); put(o, t->attrs[i].name);
            if (t->attrs[i].value[0]) { put(o, "="); put(o, t->attrs[i].value); }
        }
        put(o, t->self_closing ? "/>" : ">");
    }
    return ++o->count == o->stop_after ? 7 : 0;
}

// Tokens of `in` fed in pieces of `chunk` bytes (0: all at once).
static const char *run(const char *in, size_t chunk, int charset)
{
    static out_t o;
    ui__html_tok t;
    memset(&o, 0, sizeof o);
    ui__html_tok_init(&t, charset, on_token, &o);
    size_t len = strlen(in);
    for (size_t i = 0; i < len; i += chunk ? chunk : len) {
        size_t n = chunk && chunk < len - i ? chunk : len - i;
        CHECK(ui__html_tok_feed(&t, in + i, n) == 0);
    }
    CHECK(ui__html_tok_end(&t) == 0);
    ui__html_tok_free(&t);
    return o.buf;
}

// The expected tokens, also checked with the input split at every byte and in two pieces.
static void expect_cs(const char *in, int charset, const char *want)
{
    char *whole = strdup(run(in, 0, charset));
    if (strcmp(whole, want)) {
        fprintf(stderr, "input:  %s\nwanted: %s\ngot:    %s\n", in, want, whole);
        failures++;
    }
    const char *by1 = run(in, 1, charset);
    if (strcmp(whole, by1)) { fprintf(stderr, "byte by byte differs for: %s\n  got: %s\n", in, by1); failures++; }
    size_t len = strlen(in);
    for (size_t k = 1; k < len; k++) {
        char *a = strdup(in), *b = a + k, save = *b;
        // two feeds: [0,k) and [k,len)
        static out_t o;
        ui__html_tok t;
        memset(&o, 0, sizeof o);
        ui__html_tok_init(&t, charset, on_token, &o);
        *b = 0; ui__html_tok_feed(&t, a, k); *b = save;
        ui__html_tok_feed(&t, b, len - k);
        ui__html_tok_end(&t);
        ui__html_tok_free(&t);
        if (strcmp(whole, o.buf)) { fprintf(stderr, "split at %zu differs for: %s\n  got: %s\n", k, in, o.buf); failures++; }
        free(a);
    }
    free(whole);
}

static void expect(const char *in, const char *want) { expect_cs(in, UI__HTML_UTF8, want); }

static void test_tags(void)
{
    expect("<p>hi</p>", "<p>[hi]</p>");
    expect("<P CLASS=x>A</P>", "<p class=x>[A]</p>");
    expect("a<br>b<br/>c<br />d", "[a]<br>[b]<br/>[c]<br/>[d]");
    expect("<hr/>", "<hr/>");
    expect("<a href=\"x y\" title='t \"q\"' id=z>l</a>", "<a href=x y title=t \"q\" id=z>[l]</a>");
    expect("<input disabled name=a value=>", "<input disabled name=a value>");
    expect("<input type = text  name = \"a b\" >", "<input type=text name=a b>");
    expect("<a href=http://x/y/>t</a>", "<a href=http://x/y/>[t]</a>");
    expect("<a href=\"a>b\">t</a>", "<a href=a>b>[t]</a>");
    expect("<a b=1 b=2>", "<a b=1>");
    expect("<a =x y>", "<a =x y>");
    expect("</ p >x", "[</ p >x]");   // HTML would drop it as a bogus comment
    expect("</p x=1>", "</p>");
}

static void test_forgiving(void)
{
    expect("1 < 2 and 3 <4", "[1 < 2 and 3 <4]");
    expect("a <> b", "[a <> b]");
    expect("x </ y", "[x </ y]");
    expect("a<", "[a<]");
    expect("a</", "[a</]");
    expect("<a href=\"x", "<a href=x>");
    expect("<p", "<p>");
    expect("<p>text<b", "<p>[text]<b>");
    expect("x<!-- c -->y<!doctype html>z<?xml?>w", "[xyzw]");
    expect("<!-->a<!--->b<!---->c<!-- a -- b -->d", "[abcd]");
    expect("<!-- unterminated", "");
    expect("<![CDATA[ x ]]>t", "[t]");
    expect("<DIV\nclass\n=\n\"a\"\n>", "<div class=a>");
}

static void test_raw(void)
{
    expect("<script>var a = '<b>';</script>x", "<script></script>[x]");
    expect("<script>var s = \"</scr\" + \"ipt>\"; if (a < b) {}</script>ok", "<script></script>[ok]");
    expect("<SCRIPT>x</Script >y", "<script></script>[y]");
    expect("<style>p > a { }</style>z", "<style></style>[z]");
    expect("<script src=a.js></script>", "<script src=a.js></script>");
    expect("<script>never ends", "<script>");
    expect("<title>A &amp; <b>B</title>t", "<title>[A & <b>B]</title>[t]");
    expect("<textarea name=a>x\n<p>&lt;y&gt;</textarea>", "<textarea name=a>[x\n<p><y>]</textarea>");
    expect("<textarea></textarea>", "<textarea></textarea>");
    expect("<textarea>abc", "<textarea>[abc]");
    expect("<script>a</script/ x>q", "<script></script>[q]");
}

static void test_big_script(void)
{
    // Script text far past the keep limit is dropped, the end tag is still found.
    size_t n = 100000;
    char *s = malloc(n + 64);
    strcpy(s, "<script>");
    memset(s + 8, 'x', n);
    strcpy(s + 8 + n, "</script>after");
    CHECK(strcmp(run(s, 0, UI__HTML_UTF8), "<script></script>[after]") == 0);
    CHECK(strcmp(run(s, 777, UI__HTML_UTF8), "<script></script>[after]") == 0);
    free(s);
}

static void test_entities(void)
{
    expect("&amp;&lt;&gt;&quot;&apos;", "[&<>\"']");
    expect("&nbsp;&copy;&reg;&trade;&hellip;&mdash;&ndash;", "[\xC2\xA0\xC2\xA9\xC2\xAE\xE2\x84\xA2\xE2\x80\xA6\xE2\x80\x94\xE2\x80\x93]");
    expect("&lsquo;&rsquo;&ldquo;&rdquo;&laquo;&raquo;&bull;&middot;&deg;&times;&divide;",
           "[\xE2\x80\x98\xE2\x80\x99\xE2\x80\x9C\xE2\x80\x9D\xC2\xAB\xC2\xBB\xE2\x80\xA2\xC2\xB7\xC2\xB0\xC3\x97\xC3\xB7]");
    expect("&euro;&pound;&yen;&cent;&sect;&para;", "[\xE2\x82\xAC\xC2\xA3\xC2\xA5\xC2\xA2\xC2\xA7\xC2\xB6]");
    expect("&agrave;&Agrave;&eacute;&ntilde;&uuml;&yuml;&szlig;", "[\xC3\xA0\xC3\x80\xC3\xA9\xC3\xB1\xC3\xBC\xC3\xBF\xC3\x9F]");
    expect("&#65;&#x41;&#X42;&#8364;&#x1F600;", "[AAB\xE2\x82\xAC\xF0\x9F\x98\x80]");
    expect("&#0;&#xD800;&#x110000;&#99999999999;", "[\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD]");
    expect("&#150;&#65", "[\xE2\x80\x93" "A]");
    expect("a & b &amp c &foo; &#; &#x; AT&T &", "[a & b & c &foo; &#; &#x; AT&T &]");
    expect("&AMP;&Amp;", "[&&Amp;]");
    expect("<a title=\"&lt;&#65;&copy\" href=x&amp;y>", "<a title=<A\xC2\xA9 href=x&y>");
    expect("&amp;amp;", "[&amp;]");
    // Legacy names without ';' (18.12.2).
    expect("a&nbspb", "[a\xC2\xA0" "b]");
    expect("x &amp", "[x &]");
    expect("&copy2026", "[\xC2\xA9" "2026]");
    expect("&notit;", "[\xC2\xAC" "it;]");
    expect("&nbspx", "[\xC2\xA0x]");
    expect("&hellip &hellip", "[&hellip &hellip]");
    expect("& &; &", "[& &; &]");
    expect("&COPY &REG;&Copy", "[\xC2\xA9 \xC2\xAE&Copy]");
    // In an attribute value a legacy name followed by a letter, digit or '=' stays.
    expect("<a href=\"?a=1&copy=2\">", "<a href=?a=1&copy=2>");
    expect("<a href=\"?a=1&copy;=2\">", "<a href=?a=1\xC2\xA9=2>");
    expect("<a href=\"x&amp y\">", "<a href=x& y>");
    expect("<a href=\"&ampx\">", "<a href=&ampx>");
}

static void test_charsets(void)
{
    expect_cs("caf\xC3\xA9", UI__HTML_UTF8, "[caf\xC3\xA9]");
    expect_cs("caf\xE9", UI__HTML_LATIN1, "[caf\xC3\xA9]");
    expect_cs("\x93q\x94 \x80 \x96", UI__HTML_CP1252, "[\xE2\x80\x9Cq\xE2\x80\x9D \xE2\x82\xAC \xE2\x80\x93]");
    expect_cs("\x93q\x94", UI__HTML_LATIN1, "[\xC2\x93q\xC2\x94]");
    expect_cs("<a title=\"\xE9\">\xE9</a>", UI__HTML_LATIN1, "<a title=\xC3\xA9>[\xC3\xA9]</a>");
    // bad UTF-8: stray continuation, truncated sequence, overlong, surrogate, too large, cut at the end
    expect("a\x80z", "[a\xEF\xBF\xBDz]");
    expect("a\xC3z", "[a\xEF\xBF\xBDz]");
    expect("a\xC0\xAFz", "[a\xEF\xBF\xBD\xEF\xBF\xBDz]");
    expect("\xE0\x80\x80", "[\xEF\xBF\xBD]");
    expect("\xED\xA0\x80", "[\xEF\xBF\xBD]");
    expect("\xF4\x90\x80\x80", "[\xEF\xBF\xBD]");
    expect("\xF5z", "[\xEF\xBF\xBDz]");
    expect("ab\xE2\x82", "[ab\xEF\xBF\xBD]");
    CHECK(ui__html_charset_by_name("UTF-8") == UI__HTML_UTF8);
    CHECK(ui__html_charset_by_name("ISO-8859-1") == UI__HTML_LATIN1);
    CHECK(ui__html_charset_by_name("Windows-1252") == UI__HTML_CP1252);
    CHECK(ui__html_charset_by_name("shift_jis") == -1);
    CHECK(ui__html_charset_by_name(NULL) == -1);
}

static void test_callback_stop(void)
{
    out_t o = { .stop_after = 2 };
    ui__html_tok t;
    ui__html_tok_init(&t, UI__HTML_UTF8, on_token, &o);
    CHECK(ui__html_tok_feed(&t, "<a><b><c>", 9) == 7);
    CHECK(strcmp(o.buf, "<a><b>") == 0);
    ui__html_tok_free(&t);
}

static void test_many_attrs(void)
{
    char in[2048] = "<x";
    for (int i = 0; i < 40; i++) sprintf(in + strlen(in), " a%d=%d", i, i);
    strcat(in, ">");
    const char *got = run(in, 0, UI__HTML_UTF8);
    CHECK(strstr(got, "a31=31") && !strstr(got, "a32"));
}

int main(void)
{
    test_tags();
    test_forgiving();
    test_raw();
    test_big_script();
    test_entities();
    test_charsets();
    test_callback_stop();
    test_many_attrs();
    if (failures) { fprintf(stderr, "%d failure(s)\n", failures); return 1; }
    puts("test_ui_html_tok: ok");
    return 0;
}
