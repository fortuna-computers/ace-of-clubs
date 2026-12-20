// Host test for sdk/rss: the feed parser and the date parser. Every document is fed whole,
// in 1-byte chunks and in 7-byte chunks: the streaming path must give the same result.
// argv[1] is the directory of the fixture files.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "rss.h"
#include "rss_internal.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d (chunk %zu): %s\n", __LINE__, chunk, #c); } } while (0)
#define STREQ(a, b) do { const char *a_ = (a), *b_ = (b); if (strcmp(a_, b_) == 0) passed++; else { failed++; printf("FAIL line %d (chunk %zu): \"%s\" != \"%s\"\n", __LINE__, chunk, a_, b_); } } while (0)

static const char *dir;
static size_t chunk;        // 0: the whole buffer at once

static time_t utc(int y, int mo, int d, int h, int mi, int s)
{
    struct tm t = {.tm_year = y - 1900, .tm_mon = mo - 1, .tm_mday = d, .tm_hour = h, .tm_min = mi, .tm_sec = s};
    return timegm(&t);
}

static rss_doc *parse(const char *buf, size_t n, char *err)
{
    rss_parser *p = rss_new();
    if (!p)
        return NULL;
    size_t step = chunk ? chunk : (n ? n : 1);
    for (size_t i = 0; i < n; i += step)
        if (rss_feed(p, buf + i, n - i < step ? n - i : step) != 0)
            break;
    return rss_end(p, err, 256);
}

static char *slurp(const char *name, size_t *n)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "rb");
    if (!f) {
        printf("cannot open %s\n", path);
        exit(2);
    }
    char *b = malloc(1 << 20);
    *n = fread(b, 1, 1 << 20, f);
    fclose(f);
    return b;
}

static rss_doc *load(const char *name)
{
    size_t n;
    char *b = slurp(name, &n);
    char err[256];
    rss_doc *d = parse(b, n, err);
    free(b);
    if (!d)
        printf("%s: %s\n", name, err);
    return d;
}

static void test_rss2(void)
{
    rss_doc *d = load("rss2.xml");
    CHECK(d != NULL);
    if (!d)
        return;
    CHECK(d->format == RSS_FMT_RSS);
    STREQ(d->title, "Example Feed");
    STREQ(d->link, "http://example.org/");
    STREQ(d->description, "About the example");
    STREQ(d->charset, "UTF-8");
    CHECK(d->charset_known);
    STREQ(d->error, "");
    CHECK(d->nitems == 4);
    if (d->nitems != 4) {
        rss_free(d);
        return;
    }
    const rss_item *a = &d->items[0], *b = &d->items[1], *c = &d->items[2], *e = &d->items[3];
    STREQ(a->title, "First post");     // the channel's and the image's titles do not leak, blanks collapse
    STREQ(a->link, "http://example.org/1");
    STREQ(a->key, "guid-1");
    STREQ(a->author, "Ann");
    STREQ(a->date_raw, "Sat, 19 Dec 2026 14:05:00 +0000");
    CHECK(a->date == utc(2026, 12, 19, 14, 5, 0));
    STREQ(a->html, "<p>Full &amp; body</p>");      // content:encoded wins over description
    STREQ(a->image, "http://example.org/t1.jpg");
    CHECK(!a->truncated);

    STREQ(b->title, "Second");
    STREQ(b->key, "http://example.org/2");        // no guid: the link
    STREQ(b->html, "<p>two</p>");
    STREQ(b->author, "bob@example.org (Bob)");
    STREQ(b->date_raw, "Someday");
    CHECK(b->date == 0);                          // unparsed: raw kept, date 0
    STREQ(b->image, "http://example.org/p.jpg");  // the audio enclosure is skipped

    STREQ(c->key, "Third, only a title");         // no guid, no link: the title
    STREQ(c->html, "x");
    STREQ(c->image, "http://example.org/m.jpg");  // media:content medium="image"; the mp3 is no image

    STREQ(e->key, "");
    STREQ(e->title, "");
    STREQ(e->image, "");                          // only an audio enclosure
    rss_free(d);
}

static void test_html_forms(void)
{
    const char *esc = "<rss><channel><item><description>&lt;p&gt;a &amp;amp; b&lt;/p&gt;</description></item></channel></rss>";
    const char *cd = "<rss><channel><item><description><![CDATA[<p>a &amp; b</p>]]></description></item></channel></rss>";
    char err[256];
    rss_doc *x = parse(esc, strlen(esc), err), *y = parse(cd, strlen(cd), err);
    CHECK(x && y && x->nitems == 1 && y->nitems == 1);
    if (x && y && x->nitems == 1 && y->nitems == 1) {
        STREQ(x->items[0].html, "<p>a &amp; b</p>");
        STREQ(y->items[0].html, x->items[0].html);
    }
    rss_free(x);
    rss_free(y);

    // Markup left unescaped in the XML is written back, its text escaped.
    const char *raw = "<rss><channel><item><description>t <b class=\"x\">bo&amp;ld</b><br/><p></p></description></item></channel></rss>";
    rss_doc *r = parse(raw, strlen(raw), err);
    CHECK(r && r->nitems == 1);
    if (r && r->nitems == 1)
        STREQ(r->items[0].html, "t <b class=\"x\">bo&amp;ld</b><br/><p></p>");
    rss_free(r);
}

static void test_rdf(void)
{
    rss_doc *d = load("rdf.xml");
    CHECK(d != NULL);
    if (!d)
        return;
    CHECK(d->format == RSS_FMT_RDF);
    STREQ(d->title, "RDF Feed");
    STREQ(d->description, "rdf desc");
    CHECK(d->nitems == 1);
    if (d->nitems == 1) {
        STREQ(d->items[0].title, "A");
        STREQ(d->items[0].key, "http://r.org/a");
        STREQ(d->items[0].html, "da");
        STREQ(d->items[0].author, "Bob");
        STREQ(d->items[0].date_raw, "2026-12-18T10:00:00+02:00");
        CHECK(d->items[0].date == utc(2026, 12, 18, 8, 0, 0));
    }
    rss_free(d);
}

static void test_atom(void)
{
    rss_doc *d = load("atom.xml");
    CHECK(d != NULL);
    if (!d)
        return;
    CHECK(d->format == RSS_FMT_ATOM);
    STREQ(d->title, "Atom Feed");
    STREQ(d->description, "Sub");
    STREQ(d->link, "http://a.org/");           // rel="self" skipped
    CHECK(d->nitems == 4);
    if (d->nitems != 4) {
        rss_free(d);
        return;
    }
    const rss_item *a = &d->items[0], *b = &d->items[1], *c = &d->items[2], *e = &d->items[3];
    STREQ(a->title, "Hello there & you");      // type="html": tags stripped, entities decoded
    STREQ(a->link, "http://a.org/e1");         // rel="alternate" over rel="self"
    STREQ(a->key, "tag:a.org,2026:1");
    STREQ(a->author, "Carol");
    STREQ(a->date_raw, "2026-12-18T08:00:00Z"); // published over updated
    CHECK(a->date == utc(2026, 12, 18, 8, 0, 0));
    STREQ(a->html, "line one &amp; &lt;two&gt;<br>line two");   // type="text": escaped, newline kept

    STREQ(b->link, "http://a.org/e2");         // no rel
    STREQ(b->date_raw, "2026-12-19T09:00:00.123+05:30");
    CHECK(b->date == utc(2026, 12, 19, 3, 30, 0));
    STREQ(b->html, "<p>Hi &amp; bye</p>");     // content (html) over summary
    STREQ(b->image, "http://a.org/e2.png");    // link rel="enclosure" of an image type

    STREQ(c->html, "Only summary &amp; more");  // summary when there is no content
    STREQ(c->author, "");

    STREQ(e->html, "<p class=\"a&quot;b\">x &amp; y<br/>z</p>");   // xhtml: the div goes, the rest is written back
    rss_free(d);
}

static void test_charsets(void)
{
    char err[256];
    const char *l1 = "<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?><rss><channel><title>Caf\xe9</title></channel></rss>";
    rss_doc *d = parse(l1, strlen(l1), err);
    CHECK(d != NULL);
    if (d) {
        STREQ(d->title, "Caf\xc3\xa9");
        STREQ(d->charset, "ISO-8859-1");
        CHECK(d->charset_known);
    }
    rss_free(d);

    const char *w = "<?xml version='1.0' encoding='Windows-1252'?><rss><channel><title>\x93q\x94 \x80</title></channel></rss>";
    d = parse(w, strlen(w), err);
    CHECK(d != NULL);
    if (d)
        STREQ(d->title, "\xe2\x80\x9cq\xe2\x80\x9d \xe2\x82\xac");
    rss_free(d);

    const char *k = "<?xml version=\"1.0\" encoding=\"KOI8-R\"?><rss><channel><title>\xc1</title></channel></rss>";
    d = parse(k, strlen(k), err);
    CHECK(d != NULL);
    if (d) {
        STREQ(d->charset, "KOI8-R");
        CHECK(!d->charset_known);
        STREQ(d->title, "\xc1");        // the bytes went through unconverted
    }
    rss_free(d);

    const char *bom = "\xef\xbb\xbf<?xml version=\"1.0\"?><rss><channel><title>\xc3\xa9</title></channel></rss>";
    d = parse(bom, strlen(bom), err);
    CHECK(d != NULL);
    if (d) {
        STREQ(d->title, "\xc3\xa9");
        STREQ(d->charset, "UTF-8");
    }
    rss_free(d);
}

static void test_caps(void)
{
    char err[256];
    size_t cap = 256 * 1024;
    char *b = malloc(cap);
    size_t n = (size_t)snprintf(b, cap, "<rss><channel>");
    for (int i = 0; i < 201; i++)
        n += (size_t)snprintf(b + n, cap - n, "<item><title>t%d</title></item>", i);
    n += (size_t)snprintf(b + n, cap - n, "</channel></rss>");
    rss_doc *d = parse(b, n, err);
    CHECK(d != NULL);
    if (d) {
        CHECK(d->nitems == RSS_MAX_ITEMS);
        CHECK(d->items_dropped);
        STREQ(d->items[199].title, "t199");
        STREQ(d->error, "");
    }
    rss_free(d);

    // A 3-byte character straddles the cap: it goes whole, not in pieces.
    n = (size_t)snprintf(b, cap, "<rss><channel><item><description>");
    memset(b + n, 'a', RSS_MAX_TEXT - 1);
    n += RSS_MAX_TEXT - 1;
    n += (size_t)snprintf(b + n, cap - n, "\xe2\x82\xac\xe2\x82\xac%s</description></item></channel></rss>", "bbbb");
    d = parse(b, n, err);
    CHECK(d != NULL && d->nitems == 1);
    if (d && d->nitems == 1) {
        CHECK(strlen(d->items[0].html) == RSS_MAX_TEXT - 1);
        CHECK(d->items[0].truncated);
    }
    rss_free(d);
    free(b);
}

static void test_errors(void)
{
    char err[256] = "";
    const char *html = "<!DOCTYPE html><html><body>nothing</body></html>";
    rss_doc *d = parse(html, strlen(html), err);
    CHECK(d == NULL && errno == EBADMSG && strstr(err, "html"));
    d = parse("", 0, err);
    CHECK(d == NULL && errno == EBADMSG);
    d = parse("garbage", 7, err);
    CHECK(d == NULL && errno == EBADMSG);

    const char *cut = "<rss><channel><title>T</title><item><title>1</title></item><item><title>2</title></item><item><title>thr";
    d = parse(cut, strlen(cut), err);
    CHECK(d != NULL && d->nitems == 2 && strstr(d->error, "line 1"));
    STREQ(d ? d->title : "", "T");
    rss_free(d);

    const char *ent = "<rss><channel><item><title>ok</title></item>\n<item><title>a&nbsp;b</title></item></channel></rss>";
    d = parse(ent, strlen(ent), err);
    CHECK(d != NULL && d->nitems == 1 && strstr(d->error, "line 2"));
    rss_free(d);

    const char *whole = "<rss><channel><item><title>x</title></item></channel></rss>";
    d = parse(whole, strlen(whole), err);
    STREQ(d ? d->error : "?", "");
    rss_free(d);
    rss_free(NULL);
}

static void d_ok(const char *s, time_t want)
{
    time_t t = 12345;
    int r = rss__date(s, &t);
    if (r != 0 || t != want) {
        failed++;
        printf("FAIL date \"%s\": r=%d t=%lld want %lld\n", s, r, (long long)t, (long long)want);
    } else
        passed++;
}

static void d_bad(const char *s)
{
    time_t t = 12345;
    if (rss__date(s, &t) != -1 || t != 12345) {
        failed++;
        printf("FAIL date \"%s\" should not parse\n", s);
    } else
        passed++;
}

static void test_dates(void)
{
    time_t base = utc(2026, 12, 19, 14, 5, 0);
    d_ok("Sat, 19 Dec 2026 14:05:00 +0000", base);
    d_ok("Sat, 19 Dec 2026 14:05:00 GMT", base);
    d_ok("19 Dec 2026 14:05:00 GMT", base);                  // no weekday
    d_ok("Saturday, 19 December 2026 14:05:00 UT", base);
    d_ok("Sat, 19 Dec 2026 14:05 Z", base);                  // no seconds
    d_ok("Sat, 19 Dec 2026 14:05:00 A", base);               // military zones read as UTC
    d_ok("Sat, 19 Dec 26 14:05:00 UTC", base);               // 2-digit year
    d_ok("Sat, 19 Dec 2026 09:05:00 EST", base);
    d_ok("Sat, 19 Dec 2026 10:05:00 EDT", base);
    d_ok("Sat, 19 Dec 2026 08:05:00 CST", base);
    d_ok("Sat, 19 Dec 2026 09:05:00 CDT", base);
    d_ok("Sat, 19 Dec 2026 07:05:00 MST", base);
    d_ok("Sat, 19 Dec 2026 08:05:00 MDT", base);
    d_ok("Sat, 19 Dec 2026 06:05:00 PST", base);
    d_ok("Sat, 19 Dec 2026 07:05:00 PDT", base);
    d_ok("Sat, 19 Dec 2026 19:35:00 +0530", base);
    d_ok("Sat, 19 Dec 99 00:00:00 GMT", utc(1999, 12, 19, 0, 0, 0));
    d_ok("Tue, 29 Feb 2028 12:00:00 GMT", utc(2028, 2, 29, 12, 0, 0));   // a leap day
    d_ok("2026-12-19T14:05:00Z", base);
    d_ok("2026-12-19T14:05Z", base);
    d_ok("2026-12-19T14:05:00.250Z", base);                  // fractions
    d_ok("2026-12-19T19:35:00+05:30", base);
    d_ok("2026-12-19T08:05:00-06:00", base);
    d_ok("2026-12-19 14:05:00+00:00", base);                 // a space for T
    d_ok("2026-12-19", utc(2026, 12, 19, 0, 0, 0));
    d_ok("1970-01-01T00:00:00Z", 0);
    d_ok("  2026-12-19T14:05:00Z", base);

    d_bad("");
    d_bad("yesterday");
    d_bad("Sat, 19 Foo 2026 14:05:00 GMT");                  // bad month
    d_bad("Mon, 29 Feb 2027 12:00:00 GMT");                  // not a leap year
    d_bad("Sat, 32 Dec 2026 14:05:00 GMT");
    d_bad("Sat, 19 Dec 2026 25:05:00 GMT");
    d_bad("Sat, 19 Dec 2026 14:05:00 XYZ");                  // a zone we do not know
    d_bad("2026-13-01T00:00:00Z");
    d_bad("2026-12-19T14:05:00+99:00");
    d_bad("2026-12-19T14");
}

static void test_opml(void)
{
    char err[256];
    rss_outline *o = NULL;
    int n = -1;
    static const char nested[] =
        "<?xml version=\"1.0\"?><opml version=\"2.0\"><head><title>x</title></head><body>"
        "<outline text=\"News\"><outline text=\"A text\" title=\"A title\" type=\"rss\" xmlUrl=\"http://a/feed\"/>"
        "<outline text=\"Sub\"><outline text=\"Only text\" xmlUrl=\"http://b/feed?x=1&amp;y=2\"></outline></outline></outline>"
        "<outline xmlUrl=\"http://c/feed\"/><outline text=\"Q &quot;q&quot; &lt;&gt;\" xmlUrl=\"http://d\"/>"
        "<outline text=\"dup\" xmlUrl=\"http://a/feed\"/></body></opml>";
    CHECK(rss_opml_parse(nested, sizeof nested - 1, &o, &n, err, sizeof err) == 0);
    CHECK(n == 5);
    if (n == 5) {
        STREQ(o[0].url, "http://a/feed"); STREQ(o[0].title, "A title");
        STREQ(o[1].url, "http://b/feed?x=1&y=2"); STREQ(o[1].title, "Only text");
        STREQ(o[2].url, "http://c/feed"); STREQ(o[2].title, "");
        STREQ(o[3].title, "Q \"q\" <>");
        STREQ(o[4].url, "http://a/feed");
    }
    rss_opml_free(o, n);

    static const char rssfile[] = "<?xml version=\"1.0\"?><rss version=\"2.0\"><channel/></rss>";
    errno = 0;
    CHECK(rss_opml_parse(rssfile, sizeof rssfile - 1, &o, &n, err, sizeof err) == -1 && errno == EBADMSG);
    STREQ(err, "not OPML (root <rss>)");

    static const char broken[] = "<opml>\n<body>\n<outline xmlUrl=\"u\"></body></opml>";
    errno = 0;
    CHECK(rss_opml_parse(broken, sizeof broken - 1, &o, &n, err, sizeof err) == -1 && errno == EBADMSG);
    CHECK(strncmp(err, "line 3:", 7) == 0);

    static const char cut[] = "<opml><body><outline xmlUrl=\"u\"/>";
    errno = 0;
    CHECK(rss_opml_parse(cut, sizeof cut - 1, &o, &n, err, sizeof err) == -1 && errno == EBADMSG);

    static const char empty[] = "<opml><body/></opml>";
    CHECK(rss_opml_parse(empty, sizeof empty - 1, &o, &n, err, sizeof err) == 0 && n == 0 && o == NULL);

    // Round trip: markup characters, a newline and UTF-8 in titles.
    rss_outline in[3] = {
        {"http://x/a?b=1&c=2", "Tom & \"Jerry\" <3"},
        {"http://x/b", "Caf\xc3\xa9 \xe6\x97\xa5\xe6\x9c\xac\nline2"},
        {"http://x/c", ""},
    };
    size_t len = 0;
    char *text = rss_opml_write(in, 3, "Ace & <Clubs>", &len);
    CHECK(text != NULL && len == strlen(text));
    CHECK(rss_opml_parse(text, len, &o, &n, err, sizeof err) == 0 && n == 3);
    if (n == 3) {
        for (int i = 0; i < 3; i++)
            STREQ(o[i].url, in[i].url);
        STREQ(o[0].title, in[0].title);
        STREQ(o[1].title, in[1].title);
        STREQ(o[2].title, "http://x/c");     // an empty title is written as the URL
    }
    rss_opml_free(o, n);
    free(text);
}

int main(int argc, char **argv)
{
    dir = argc > 1 ? argv[1] : ".";
    static const size_t chunks[] = {0, 1, 7};
    for (size_t i = 0; i < sizeof chunks / sizeof chunks[0]; i++) {
        chunk = chunks[i];
        test_rss2();
        test_html_forms();
        test_rdf();
        test_atom();
        test_charsets();
        test_caps();
        test_errors();
    }
    chunk = 0;
    test_dates();
    test_opml();
    printf("%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
