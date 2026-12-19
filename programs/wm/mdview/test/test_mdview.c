// Host test for mdview_link.c.
#include <stdio.h>
#include <string.h>

#include "mdview_link.h"

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failed++; } } while (0)

int main(void)
{
    size_t n = 99;
    CHECK(ml_classify("#intro", &n) == ML_ANCHOR);
    CHECK(ml_classify("#", NULL) == ML_ANCHOR);
    CHECK(ml_classify("https://x.org/a.md", NULL) == ML_OTHER);
    CHECK(ml_classify("mailto:a@b.c", NULL) == ML_OTHER);
    CHECK(ml_classify("pic.png", NULL) == ML_OTHER);
    CHECK(ml_classify("", NULL) == ML_OTHER);
    CHECK(ml_classify("notes.md", &n) == ML_MD && n == 8);
    CHECK(ml_classify("../x/Notes.MD#sec", &n) == ML_MD && n == 13);
    CHECK(ml_classify("a.md#b.png", &n) == ML_MD && n == 4);
    CHECK(ml_classify("pages/Index.HTML#top", &n) == ML_MD && n == 16);
    CHECK(ml_classify("a.htm", &n) == ML_MD && n == 5);
    CHECK(ml_classify("dir/.html", NULL) == ML_OTHER);
    CHECK(ml_classify("a.png#x.md", NULL) == ML_OTHER);
    CHECK(ml_classify("dir/.md", NULL) == ML_OTHER);   // no name
    CHECK(ml_classify("md", NULL) == ML_OTHER);
    CHECK(ml_classify("c:/a.md", NULL) == ML_OTHER);   // a scheme, as far as we can tell
    if (failed == 0)
        printf("test_mdview: all passed\n");
    return failed != 0;
}
