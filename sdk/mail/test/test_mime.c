// Host test for mime.c.
#include <stdio.h>
#include <string.h>

#include "mime.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static int hdr(const char *h, const char *name, const char *want)
{
    char v[200];
    long n = mime_header_get(h, strlen(h), name, v, sizeof v);
    if (want == NULL)
        return n == -1;
    if (n < 0 || strcmp(v, want) != 0 || (size_t)n != strlen(want))
        printf("  header %s: got '%s', wanted '%s'\n", name, n < 0 ? "(none)" : v, want);
    return n >= 0 && strcmp(v, want) == 0;
}

static int words(const char *in, const char *want)
{
    char o[300];
    mime_decode_words(in, o, sizeof o);
    if (strcmp(o, want) != 0)
        printf("  words '%s': got '%s', wanted '%s'\n", in, o, want);
    return strcmp(o, want) == 0;
}

static int param(const char *v, const char *name, const char *want)
{
    char o[300];
    long n = mime_param(v, name, o, sizeof o);
    if (want == NULL)
        return n == -1;
    if (n < 0 || strcmp(o, want) != 0)
        printf("  param %s of '%s': got '%s', wanted '%s'\n", name, v, n < 0 ? "(none)" : o, want);
    return n >= 0 && strcmp(o, want) == 0;
}

static int utf8(const char *cs, const char *in, const char *want)
{
    char o[100];
    long n = mime_to_utf8(cs, in, strlen(in), o, sizeof o);
    if (want == NULL)
        return n == -1;
    return n >= 0 && strcmp(o, want) == 0;
}

static int html(const char *in, const char *want)
{
    char o[400];
    mime_strip_html(in, strlen(in), o, sizeof o);
    if (strcmp(o, want) != 0)
        printf("  html: got '%s', wanted '%s'\n", o, want);
    return strcmp(o, want) == 0;
}

int main(void)
{
    // Headers: case-blind, folded, the end of the block, a prefix is not a match.
    const char *h = "From: a@b.c\r\nSubject: one\r\n\ttwo   three\r\n  four\r\nTo-Do: x\r\nX-Empty:\r\n\r\nSubject: body\r\n";
    CHECK(hdr(h, "subject", "one two   three four"));
    CHECK(hdr(h, "FROM", "a@b.c"));
    CHECK(hdr(h, "To", NULL));
    CHECK(hdr(h, "X-Empty", ""));
    CHECK(hdr("Subject: lf only\nX: y\n", "Subject", "lf only"));
    CHECK(hdr("Subject: end", "Subject", "end"));
    {
        char v[6];
        CHECK(mime_header_get("Subject: abcdefghij\r\n", 21, "Subject", v, sizeof v) == 5 && strcmp(v, "abcde") == 0);
    }

    // RFC 2047.
    CHECK(words("plain text", "plain text"));
    CHECK(words("=?UTF-8?B?w6l0w6k=?=", "été"));
    CHECK(words("=?utf-8?q?caf=C3=A9_au_lait?=", "café au lait"));
    CHECK(words("=?UTF-8?B?SGVs?= =?UTF-8?B?bG8=?=", "Hello"));                  // blank between words dropped
    CHECK(words("=?UTF-8?B?SGVs?=\r\n =?UTF-8?B?bG8=?= end", "Hello end"));
    CHECK(words("Re: =?ISO-8859-1?Q?Caf=E9?= bar", "Re: Café bar"));             // blank before a plain word kept
    CHECK(words("=?utf-8?Q?a?= b =?utf-8?Q?c?=", "a b c"));
    CHECK(words("=?UTF-8*en?Q?hi?=", "hi"));                                    // language suffix
    CHECK(words("=?UTF-8?B?!!!bad?= x", "=?UTF-8?B?!!!bad?= x"));              // bad base64: raw
    CHECK(words("=?KOI8-R?Q?abc?= x", "=?KOI8-R?Q?abc?= x"));                  // unknown charset: raw
    CHECK(words("=?UTF-8?X?abc?=", "=?UTF-8?X?abc?="));
    CHECK(words("=?UTF-8?Q?abc", "=?UTF-8?Q?abc"));                             // unterminated
    CHECK(words("=?windows-1252?Q?=93hi=94?=", "\xE2\x80\x9Chi\xE2\x80\x9D"));
    {
        char o[8];
        size_t n = mime_decode_words("=?UTF-8?B?w6l0w6k=?= xx", o, sizeof o);
        CHECK(n == strlen(o) && n <= 7);                                         // cut on a character boundary
        CHECK(strcmp(o, "\xC3\xA9t\xC3\xA9 x") == 0);
    }

    // Parameters.
    CHECK(param("text/plain; charset=utf-8", "charset", "utf-8"));
    CHECK(param("text/plain; charset=\"ISO-8859-1\"; format=flowed", "charset", "ISO-8859-1"));
    CHECK(param("TEXT/PLAIN; CHARSET=x", "charset", "x"));
    CHECK(param("multipart/mixed; boundary=\"----=_Part_1;x\"", "boundary", "----=_Part_1;x"));
    CHECK(param("multipart/mixed;\r\n boundary=abc", "boundary", "abc"));
    CHECK(param("text/plain", "charset", NULL));
    CHECK(param("attachment; filename=\"a \\\"b\\\".txt\"", "filename", "a \"b\".txt"));
    CHECK(param("attachment; filename*=UTF-8''caf%C3%A9.txt", "filename", "café.txt"));
    CHECK(param("attachment; filename*=iso-8859-1'en'caf%E9.txt", "filename", "café.txt"));
    CHECK(param("attachment; filename*0=\"long \"; filename*1=\"name.txt\"", "filename", "long name.txt"));
    CHECK(param("attachment; filename*0*=UTF-8''caf%C3%A9; filename*1*=%20x.txt", "filename", "café x.txt"));
    CHECK(param("attachment; filename=old.txt; filename*=UTF-8''new.txt", "filename", "new.txt"));
    CHECK(param("attachment; filename*=UTF-8''new.txt; filename=old.txt", "filename", "new.txt"));
    CHECK(param("attachment; filename=\"=?UTF-8?B?w6l0w6k=?=.pdf\"", "filename", "été.pdf"));
    CHECK(param("inline; name=\"x.png\"", "filename", NULL));
    CHECK(param("inline; filenamex=\"x.png\"", "filename", NULL));
    CHECK(param("text/plain; charset", "charset", NULL));

    // Quoted-printable.
    {
        uint8_t o[100];
        size_t used;
        const char *in = "a=3Db =C3=A9 long=\r\nline=\nx =ZZ end";
        size_t n = mime_qp_decode(in, strlen(in), o, sizeof o, &used);
        CHECK(n == strlen("a=b \xC3\xA9 longlinex =ZZ end") && memcmp(o, "a=b \xC3\xA9 longlinex =ZZ end", n) == 0);
        CHECK(used == strlen(in));
        // An escape cut by the end of the chunk is left for the next one.
        n = mime_qp_decode("ab=C", 4, o, sizeof o, &used);
        CHECK(n == 2 && used == 2);
        n = mime_qp_decode("ab=", 3, o, sizeof o, &used);
        CHECK(n == 2 && used == 2);
        n = mime_qp_decode("ab=\r", 4, o, sizeof o, &used);
        CHECK(n == 2 && used == 2);
        n = mime_qp_decode("=3d", 3, o, sizeof o, &used);
        CHECK(n == 1 && o[0] == '=' && used == 3);
    }

    // Base64 bodies.
    {
        uint8_t o[100];
        CHECK(mime_b64_decode("SGVsbG8sIHdvcmxk\r\nIQ==\r\n", 24, o, sizeof o) == 13 && memcmp(o, "Hello, world!", 13) == 0);
        CHECK(mime_b64_decode("SGVsbG8=", 8, o, sizeof o) == 5);
        CHECK(mime_b64_decode("SGVsbG8", 7, o, sizeof o) == -1);                 // truncated group
        CHECK(mime_b64_decode("SGV$bG8=", 8, o, sizeof o) == -1);
        CHECK(mime_b64_decode("SGVsbG8=", 8, o, 3) == -1);                       // out full
        // Streaming: chunks that split a group and a line break.
        mime_b64_t st;
        mime_b64_init(&st);
        long a = mime_b64_feed(&st, "SGVs", 4, o, sizeof o);
        long b = mime_b64_feed(&st, "bG8s\r", 5, o + a, sizeof o - (size_t)a);
        long c = mime_b64_feed(&st, "\nIHdv", 5, o + a + b, sizeof o - (size_t)(a + b));
        long d = mime_b64_feed(&st, "cmxkIQ==", 8, o + a + b + c, sizeof o - (size_t)(a + b + c));
        CHECK(a >= 0 && b >= 0 && c >= 0 && d >= 0 && (size_t)(a + b + c + d) == 13 && memcmp(o, "Hello, world!", 13) == 0);
        CHECK(mime_b64_feed(&st, "AAAA", 4, o, sizeof o) == 0);                 // after the padding: ignored
    }

    // Charsets.
    CHECK(utf8("iso-8859-1", "caf\xE9", "café"));
    CHECK(utf8("ISO-8859-1", "\xA0x", "\xC2\xA0x"));
    CHECK(utf8("windows-1252", "\x93q\x94 \x80", "\xE2\x80\x9Cq\xE2\x80\x9D \xE2\x82\xAC"));
    CHECK(utf8("iso-8859-15", "\xA4", "\xE2\x82\xAC"));
    CHECK(utf8("utf-8", "caf\xC3\xA9", "café"));
    CHECK(utf8("us-ascii", "plain", "plain"));
    CHECK(utf8("utf-8", "a\xFF" "b\xC3", "a?b?"));                              // invalid bytes
    CHECK(utf8("koi8-r", "x", NULL));
    CHECK(utf8(NULL, "x", NULL));
    {
        char o[4];
        CHECK(mime_to_utf8("iso-8859-1", "\xE9\xE9", 2, o, sizeof o) == 2);      // 3rd would not fit with the NUL
    }

    // HTML.
    CHECK(html("<p>Hello <b>big</b>   world</p><p>Next</p>", "Hello big world\n\nNext"));
    CHECK(html("a<br>b<br/>c", "a\nb\nc"));
    CHECK(html("<div>one</div><div>two</div>", "one\n\ntwo"));
    CHECK(html("<ul><li>x</li><li>y</li></ul>", "x\ny"));
    CHECK(html("a<script>var x = '<b>';</script>b<style>p{}</style>c", "abc"));
    CHECK(html("a<SCRIPT type=x>1</SCRIPT >b", "ab"));
    CHECK(html("a<!-- <b>hidden</b> -->b", "ab"));
    CHECK(html("<a href=\"x>y\">link</a>", "link"));
    CHECK(html("1 &lt; 2 &amp;&amp; 3 &gt; 2 &quot;q&quot; &#233;&#x20AC; &nbsp;z", "1 < 2 && 3 > 2 \"q\" é€ z"));
    CHECK(html("&unknown; &amp", "&unknown; &amp"));
    CHECK(html("a < b", "a < b"));
    CHECK(html("<html>\n<body>\n  text\n  more\n</body>\n</html>", "text more"));
    CHECK(html("<br><br><br><br>x<br><br><br>", "x"));
    CHECK(html("<p>unterminated <b", "unterminated"));
    {
        char o[8];
        size_t n = mime_strip_html("<p>caf\xC3\xA9 au lait", 16, o, sizeof o);
        CHECK(n == strlen(o) && strcmp(o, "caf\xC3\xA9 a") == 0);
    }

    printf("test_mime: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
