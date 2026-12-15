// Host test for httpd_list.c.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "httpd_list.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static int has(const httpd_buf_t *b, const char *s)
{
    return b->data != NULL && strstr(b->data, s) != NULL;
}

static const char *pos(const httpd_buf_t *b, const char *s)
{
    return b->data ? strstr(b->data, s) : NULL;
}

int main(void)
{
    setenv("TZ", "UTC0", 1);
    tzset();

    char size[16];
    httpd_size_text(0, size, sizeof size);
    CHECK(strcmp(size, "0 B") == 0);
    httpd_size_text(1023, size, sizeof size);
    CHECK(strcmp(size, "1023 B") == 0);
    httpd_size_text(1024, size, sizeof size);
    CHECK(strcmp(size, "1.0 KB") == 0);
    httpd_size_text(1536, size, sizeof size);
    CHECK(strcmp(size, "1.5 KB") == 0);
    httpd_size_text(5ul * 1024 * 1024, size, sizeof size);
    CHECK(strcmp(size, "5.0 MB") == 0);
    httpd_size_text(4294967295ul, size, sizeof size);
    CHECK(strcmp(size, "4095.9 MB") == 0);

    httpd_entry_t e[] = {
        { "zeta.txt", 0, 1023, 0 },
        { "<a&b>.txt", 0, 0, 86400 },
        { "say \"hi\"", 0, 1024, 0 },
        { "my dir", 1, 0, 1765000000 },
        { "Alpha", 1, 0, 0 },
        { "\xc3\xa9t\xc3\xa9.md", 0, 5ul * 1024 * 1024, 0 },
    };
    httpd_buf_t b = { 0 };
    CHECK(httpd_list("/sd/x y/", e, sizeof e / sizeof e[0], "p{color:red}\n", "var x=1;\n", &b) == 0);
    CHECK(!b.oom && strlen(b.data) == b.len);
    CHECK(has(&b, "<title>/sd/x y/</title>"));
    CHECK(has(&b, "<h1>/sd/x y/</h1>"));
    CHECK(has(&b, "<a href=\"../\">"));
    CHECK(has(&b, "<!-- page script -->"));
    CHECK(has(&b, "<style>\np{color:red}\n</style>"));
    CHECK(has(&b, "<!-- page script -->\n<script>\nvar x=1;\n</script>"));
    CHECK(has(&b, "<body data-path=\"/sd/x y/\" data-writable=\"1\">"));

    // escaping and encoding
    CHECK(has(&b, "data-name=\"&lt;a&amp;b&gt;.txt\" data-dir=\"0\""));
    CHECK(has(&b, "href=\"%3Ca%26b%3E.txt\">&lt;a&amp;b&gt;.txt</a>"));
    CHECK(has(&b, "data-name=\"say &quot;hi&quot;\""));
    CHECK(has(&b, "href=\"say%20%22hi%22\""));
    CHECK(has(&b, "href=\"my%20dir/\">my dir/</a>"));
    CHECK(has(&b, "data-name=\"my dir\" data-dir=\"1\""));
    CHECK(has(&b, "href=\"%C3%A9t%C3%A9.md\""));
    CHECK(!has(&b, "<a&b>"));

    // sizes (files only) and dates
    CHECK(has(&b, ">1023 B<"));
    CHECK(has(&b, ">1.0 KB<"));
    CHECK(has(&b, ">5.0 MB<"));
    CHECK(has(&b, ">0 B</td><td>1970-01-02 00:00<"));
    CHECK(has(&b, "my dir/</a></td><td class=\"size\"></td><td>2025-12-06 05:46<"));

    // folders first, then by name (strcmp: upper case before lower, UTF-8 last)
    const char *alpha = pos(&b, "data-name=\"Alpha\""), *mydir = pos(&b, "data-name=\"my dir\"");
    const char *lt = pos(&b, "data-name=\"&lt;"), *say = pos(&b, "data-name=\"say"),
               *zeta = pos(&b, "data-name=\"zeta"), *ete = pos(&b, "data-name=\"\xc3\xa9");
    CHECK(alpha && mydir && lt && say && zeta && ete);
    CHECK(alpha < mydir && mydir < lt && lt < say && say < zeta && zeta < ete);
    httpd_buf_free(&b);

    // the root has no parent link; an empty folder is a table with a header only
    CHECK(httpd_list("/", NULL, 0, NULL, NULL, &b) == 0);
    CHECK(!has(&b, "../"));
    CHECK(has(&b, "<h1>/</h1>"));
    CHECK(has(&b, "<th>Name</th>"));
    CHECK(has(&b, "data-path=\"/\" data-writable=\"0\""));
    CHECK(!has(&b, "<style>") && !has(&b, "<script>"));
    httpd_buf_free(&b);
    CHECK(httpd_list("/sys/", NULL, 0, NULL, NULL, &b) == 0);
    CHECK(has(&b, "data-path=\"/sys/\" data-writable=\"0\""));
    httpd_buf_free(&b);
    CHECK(httpd_list("/sd/", NULL, 0, NULL, NULL, &b) == 0);
    CHECK(has(&b, "data-writable=\"1\""));
    httpd_buf_free(&b);
    CHECK(b.data == NULL && b.len == 0);

    printf("test_httpd_list: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
