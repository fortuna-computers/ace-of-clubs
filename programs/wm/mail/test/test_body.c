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
    // body_pick: both text parts, attachments skipped
    mime_part_t kids[3] = { leaf("text", "html", "7bit", "", ""), leaf("text", "plain", "7bit", "", "attachment"),
                            leaf("text", "plain", "7bit", "", "") };
    mime_part_t root = leaf("multipart", "alternative", "", "", "");
    root.kids = kids;
    root.nkids = 3;
    const mime_part_t *pl, *ht;
    body_pick(&root, &pl, &ht);
    CHECK(pl == &kids[2] && ht == &kids[0]);
    root.nkids = 2;
    body_pick(&root, &pl, &ht);
    CHECK(pl == NULL && ht == &kids[0]);
    mime_part_t img = leaf("image", "png", "base64", "", "");
    body_pick(&img, &pl, &ht);
    CHECK(pl == NULL && ht == NULL);
    body_pick(NULL, &pl, &ht);
    CHECK(pl == NULL && ht == NULL);

    // body_decode
    mime_part_t qp = leaf("text", "plain", "quoted-printable", "iso-8859-1", "");
    char *t = body_decode(&qp, "caf=E9 =\r\nok", 12);
    CHECK(t != NULL && strcmp(t, "caf\xc3\xa9 ok") == 0);
    free(t);
    mime_part_t b64 = leaf("text", "plain", "base64", "utf-8", "");
    t = body_decode(&b64, "aGVsbG8K", 8);
    CHECK(t != NULL && strcmp(t, "hello\n") == 0);
    free(t);
    CHECK(body_decode(&b64, "a$b", 3) == NULL);
    mime_part_t weird = leaf("text", "plain", "7bit", "x-nonsense", "");
    t = body_decode(&weird, "ab\xe9", 3);
    CHECK(t != NULL && strcmp(t, "ab\xc3\xa9") == 0);
    free(t);

    // body_text: HTML comes as plain text, plain text as body_decode gives it
    mime_part_t html = leaf("text", "html", "7bit", "utf-8", "");
    t = body_text(&html, "<p>Hi <b>there</b></p><script>x()</script>", 41);
    CHECK(t != NULL && strstr(t, "Hi there") != NULL && strchr(t, '<') == NULL && strstr(t, "x()") == NULL);
    free(t);
    t = body_text(&qp, "caf=E9", 6);
    CHECK(t != NULL && strcmp(t, "caf\xc3\xa9") == 0);
    free(t);

    // body_render: header block, escaping, line breaks
    const char *hdr = "From: =?UTF-8?Q?Jos=C3=A9?= <j@x.org>\r\nSubject: Re: [a] 1.\r\nDate: Mon, 1 Jan 2024 10:00:00 +0000\r\n\r\n";
    t = body_render(hdr, strlen(hdr), NULL, 0, "    * hello_world\nsecond\n\nnew para\n");
    CHECK(t != NULL);
    CHECK(strstr(t, "**From:** Jos\xc3\xa9 <j@x\\.org>") == NULL);        // < must be escaped
    CHECK(strstr(t, "**From:** Jos\xc3\xa9 \\<j\\@x\\.org\\>\\\n") != NULL);
    CHECK(strstr(t, "**Subject:** Re\\: \\[a\\] 1\\.\n\n---\n") != NULL);
    CHECK(strstr(t, "**Date:** Mon\\, 1 Jan 2024 10\\:00\\:00 \\+0000\\\n**Subject:**") != NULL);
    CHECK(strstr(t, "\n---\n") != NULL);
    CHECK(strstr(t, "\\* hello\\_world\\\nsecond\n\nnew para\n") != NULL);
    CHECK(strstr(t, "**To:**") == NULL);
    free(t);
    t = body_render(NULL, 0, NULL, 0, "a\r\nb\r\n");
    CHECK(t != NULL && strcmp(t, "a\\\nb\n") == 0);
    free(t);
    t = body_render(NULL, 0, NULL, 0, "");
    CHECK(t != NULL && t[0] == '\0');
    free(t);
    // a long text is cut at a character boundary, with a note
    size_t n = BODY_TEXT_MAX + 100;
    char *big = malloc(n + 1);
    memset(big, 0xc3, n);
    for (size_t i = 1; i < n; i += 2)
        big[i] = (char)0xa9;
    big[n] = '\0';
    t = body_render(NULL, 0, NULL, 0, big);
    CHECK(t != NULL && strstr(t, "the rest is not shown") != NULL);
    free(t);
    free(big);

    // attachments, the cid lookup, remote images, the HTML header block
    {
        mime_part_t related = leaf("multipart", "related", "", "", "");
        mime_part_t rk[4] = { leaf("text", "html", "7bit", "utf-8", ""), leaf("image", "png", "base64", "", "inline"),
                              leaf("application", "pdf", "base64", "", "attachment"), leaf("text", "plain", "7bit", "", "") };
        snprintf(rk[1].id, sizeof rk[1].id, "<Logo.1@Example.org>");
        snprintf(rk[1].section, sizeof rk[1].section, "2");
        snprintf(rk[2].filename, sizeof rk[2].filename, "caf\xc3\xa9 <1>.pdf");
        snprintf(rk[2].section, sizeof rk[2].section, "3");
        rk[1].size = 100;
        rk[2].size = 4096;
        related.kids = rk;
        related.nkids = 4;
        body_att_t atts[BODY_ATT_MAX];
        size_t na = body_attachments(&related, &rk[0], atts, BODY_ATT_MAX);
        CHECK(na == 2);      // the inline image and the pdf; the plain part has no name
        CHECK(strcmp(atts[0].name, "image/png") == 0 && strcmp(atts[0].section, "2") == 0);
        CHECK(strcmp(atts[1].section, "3") == 0 && atts[1].size == 4096);
        CHECK(body_attachments(&related, &rk[0], atts, 1) == 1);
        CHECK(body_attachments(&related, &rk[0], atts, 0) == 0);
        CHECK(body_find_cid(&related, "cid:Logo.1@Example.org") == &rk[1]);
        CHECK(body_find_cid(&related, "CID:logo.1@example.org") == &rk[1]);     // case-blind fallback
        CHECK(body_find_cid(&related, "cid:other@x") == NULL);
        CHECK(body_find_cid(&related, "cid:") == NULL);
        CHECK(body_find_cid(&related, "http://x/y") == NULL);
        CHECK(body_find_cid(NULL, "cid:a") == NULL);

        const char *h1 = "<p><IMG alt=x SRC=\"https://t.example/p.gif\"></p>";
        CHECK(body_has_remote_images(h1, strlen(h1)));
        const char *h2 = "<img src='http://a/b'>";
        CHECK(body_has_remote_images(h2, strlen(h2)));
        const char *h3 = "<img src=\"cid:logo\"> <a href=\"http://x\">http://y</a> <imgx src=http://z>";
        CHECK(!body_has_remote_images(h3, strlen(h3)));
        CHECK(!body_has_remote_images("", 0));

        const char *hd = "From: =?UTF-8?Q?Jos=C3=A9?= <j@x.org>\r\nSubject: a & b\r\n\r\n";
        char *x = body_html_head(hd, strlen(hd), atts, na, true);
        CHECK(x != NULL);
        CHECK(x != NULL && strstr(x, "<b>From:</b> Jos&#233; &lt;j@x.org&gt;<br>") != NULL);
        CHECK(x != NULL && strstr(x, "a &amp; b") != NULL);
        CHECK(x != NULL && strstr(x, "href=\"mail:save:1\">image/png") == NULL);
        CHECK(x != NULL && strstr(x, "href=\"mail:save:0\">image/png (") != NULL);
        CHECK(x != NULL && strstr(x, "caf&#233; &lt;1&gt;.pdf (3 KB)</a>") != NULL);   // 4096 base64 bytes -> 3072
        CHECK(x != NULL && strstr(x, "mail:images") != NULL);
        for (const char *p = x; x != NULL && *p != '\0'; p++)
            CHECK((unsigned char)*p < 0x80);
        free(x);
        x = body_html_head(hd, strlen(hd), NULL, 0, false);
        CHECK(x != NULL && strstr(x, "Attachments") == NULL && strstr(x, "mail:images") == NULL);
        free(x);
        x = body_render(hd, strlen(hd), atts, na, "hi");
        CHECK(x != NULL && strstr(x, "**Attachments:** [image\\/png (1 KB)](mail:save:0), [") != NULL);
        CHECK(x != NULL && strstr(x, "\\\n**Attachments:**") != NULL && strstr(x, ")\n\n---\n") != NULL);
        free(x);
        x = body_render(NULL, 0, atts, na, "hi");   // attachments only: no break at all
        CHECK(x != NULL && strncmp(x, "**Attachments:**", 16) == 0 && strstr(x, ")\n\n---\n") != NULL);
        free(x);
        const char *one = "Subject: s\r\n\r\n";   // one header only
        x = body_render(one, strlen(one), NULL, 0, "hi");
        CHECK(x != NULL && strcmp(x, "**Subject:** s\n\n---\n\nhi") == 0);
        free(x);
        uint8_t *bin;
        size_t bn;
        bin = body_transfer_decode(&rk[1], "aGk=", 4, &bn);
        CHECK(bin != NULL && bn == 2 && memcmp(bin, "hi", 3) == 0);
        free(bin);
    }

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
