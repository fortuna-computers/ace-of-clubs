// Host test for body.c: part choice, decoding, Markdown escaping, INTERNALDATE.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "body.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static mime_part_t leaf(const char *type, const char *sub, const char *enc, const char *cs, const char *disp)
{
    mime_part_t p;
    memset(&p, 0, sizeof p);
    snprintf(p.type, sizeof p.type, "%s", type);
    snprintf(p.subtype, sizeof p.subtype, "%s", sub);
    snprintf(p.encoding, sizeof p.encoding, "%s", enc);
    snprintf(p.charset, sizeof p.charset, "%s", cs);
    snprintf(p.disposition, sizeof p.disposition, "%s", disp);
    return p;
}

int main(void)
{
    // body_pick: plain preferred, attachments skipped, html as a fallback
    mime_part_t kids[3] = { leaf("text", "html", "7bit", "", ""), leaf("text", "plain", "7bit", "", "attachment"),
                            leaf("text", "plain", "7bit", "", "") };
    mime_part_t root = leaf("multipart", "alternative", "", "", "");
    root.kids = kids;
    root.nkids = 3;
    bool html;
    CHECK(body_pick(&root, &html) == &kids[2] && !html);
    root.nkids = 2;
    CHECK(body_pick(&root, &html) == &kids[0] && html);
    mime_part_t img = leaf("image", "png", "base64", "", "");
    CHECK(body_pick(&img, &html) == NULL && !html);
    CHECK(body_pick(NULL, &html) == NULL);

    // body_decode
    mime_part_t qp = leaf("text", "plain", "quoted-printable", "iso-8859-1", "");
    char *t = body_decode(&qp, "caf=E9 =\r\nok", 12, false);
    CHECK(t != NULL && strcmp(t, "caf\xc3\xa9 ok") == 0);
    free(t);
    mime_part_t b64 = leaf("text", "plain", "base64", "utf-8", "");
    t = body_decode(&b64, "aGVsbG8K", 8, false);
    CHECK(t != NULL && strcmp(t, "hello\n") == 0);
    free(t);
    CHECK(body_decode(&b64, "a$b", 3, false) == NULL);
    mime_part_t h = leaf("text", "html", "7bit", "utf-8", "");
    t = body_decode(&h, "<p>Hi <b>you</b></p><script>x</script>", 38, true);
    CHECK(t != NULL && strstr(t, "Hi you") != NULL && strstr(t, "script") == NULL);
    free(t);
    mime_part_t weird = leaf("text", "plain", "7bit", "x-nonsense", "");
    t = body_decode(&weird, "ab\xe9", 3, false);
    CHECK(t != NULL && strcmp(t, "ab\xc3\xa9") == 0);
    free(t);

    // body_render: header block, escaping, line breaks
    const char *hdr = "From: =?UTF-8?Q?Jos=C3=A9?= <j@x.org>\r\nSubject: Re: [a] 1.\r\nDate: Mon, 1 Jan 2024 10:00:00 +0000\r\n\r\n";
    t = body_render(hdr, strlen(hdr), "    * hello_world\nsecond\n\nnew para\n");
    CHECK(t != NULL);
    CHECK(strstr(t, "**From:** Jos\xc3\xa9 <j@x\\.org>") == NULL);        // < must be escaped
    CHECK(strstr(t, "**From:** Jos\xc3\xa9 \\<j\\@x\\.org\\>\\\n") != NULL);
    CHECK(strstr(t, "**Subject:** Re\\: \\[a\\] 1\\.\\\n") != NULL);
    CHECK(strstr(t, "\n---\n") != NULL);
    CHECK(strstr(t, "\\* hello\\_world\\\nsecond\n\nnew para\n") != NULL);
    CHECK(strstr(t, "**To:**") == NULL);
    free(t);
    t = body_render(NULL, 0, "a\r\nb\r\n");
    CHECK(t != NULL && strcmp(t, "a\\\nb\n") == 0);
    free(t);
    t = body_render(NULL, 0, "");
    CHECK(t != NULL && t[0] == '\0');
    free(t);
    // a long text is cut at a character boundary, with a note
    size_t n = BODY_TEXT_MAX + 100;
    char *big = malloc(n + 1);
    memset(big, 0xc3, n);
    for (size_t i = 1; i < n; i += 2)
        big[i] = (char)0xa9;
    big[n] = '\0';
    t = body_render(NULL, 0, big);
    CHECK(t != NULL && strstr(t, "the rest is not shown") != NULL);
    free(t);
    free(big);

    // body_parse_internaldate
    CHECK(body_parse_internaldate("17-Jul-1996 02:44:25 -0700") == 837596665);
    CHECK(body_parse_internaldate(" 1-Jan-1970 00:00:00 +0000") == 0 + 0);
    CHECK(body_parse_internaldate("1-Jan-2024 01:00:00 +0100") == 1704067200);
    CHECK(body_parse_internaldate("garbage") == 0);
    CHECK(body_parse_internaldate("") == 0);

    // body_stream: chunks cut anywhere decode as the whole
    {
        uint8_t out[64];
        body_stream_t st;
        body_stream_init(&st, "base64");
        long a = body_stream_feed(&st, "SGVsbG8s", 8, out);
        long b = body_stream_feed(&st, "IHdvcmxk\r\nIQ==", 14, out + a);
        CHECK(a >= 0 && b >= 0 && a + b == 13 && memcmp(out, "Hello, world!", 13) == 0);
        body_stream_init(&st, "base64");
        CHECK(body_stream_feed(&st, "A*B=", 4, out) == -1 && errno == EILSEQ);
        const char *qp = "caf=C3=A9 =\r\nok=3D";
        size_t ql = strlen(qp);
        for (size_t cut = 0; cut <= ql; cut++) {
            body_stream_init(&st, "quoted-printable");
            long x = body_stream_feed(&st, qp, cut, out);
            long y = body_stream_feed(&st, qp + cut, ql - cut, out + x);
            CHECK(x >= 0 && y >= 0 && x + y == 9 && memcmp(out, "caf\xc3\xa9 ok=", 9) == 0);
        }
        body_stream_init(&st, "7bit");
        CHECK(body_stream_feed(&st, "a=b", 3, out) == 3 && memcmp(out, "a=b", 3) == 0);
    }

    printf("test_body: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
