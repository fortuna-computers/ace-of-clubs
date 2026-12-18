// Host test for iv_core.c.
#include <stdio.h>
#include <string.h>

#include "iv_core.h"

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failed++; } } while (0)

static bool same(const char *a, const char *b)
{
    return a != NULL && strcmp(a, b) == 0;
}

int main(void)
{
    const char *yes[] = { "a.png", "A.JPG", "b.jpeg", "c.Gif", "d.bmp", "e.fvb", "f.FVB.GZ", ".png" };
    const char *no[] = { "g.gz", "h.txt", "png", "x.png.txt", "" };
    for (unsigned i = 0; i < sizeof yes / sizeof *yes; i++)
        CHECK(iv_is_image(yes[i]));
    for (unsigned i = 0; i < sizeof no / sizeof *no; i++)
        CHECK(!iv_is_image(no[i]));

    CHECK(iv_is_fvb("e.fvb") && iv_is_fvb("f.fvb.gz") && iv_is_fvb("E.FVB"));
    CHECK(!iv_is_fvb("a.png") && !iv_is_fvb("x.gz") && !iv_is_fvb(""));

    const char *dir[] = { "b.png", "notes.txt", "A.jpg", "c.GIF" };
    CHECK(same(iv_neighbor(dir, 4, "A.jpg", 1), "b.png"));
    CHECK(same(iv_neighbor(dir, 4, "b.png", 1), "c.GIF"));
    CHECK(same(iv_neighbor(dir, 4, "c.GIF", 1), "A.jpg"));    // wraps
    CHECK(same(iv_neighbor(dir, 4, "A.jpg", -1), "c.GIF"));   // wraps
    CHECK(same(iv_neighbor(dir, 4, "c.GIF", -1), "b.png"));
    CHECK(same(iv_neighbor(dir, 4, "b0.png", 1), "c.GIF"));   // cur not in the list
    CHECK(same(iv_neighbor(dir, 4, "b0.png", -1), "b.png"));
    const char *one[] = { "x.png", "y.txt" };
    CHECK(same(iv_neighbor(one, 2, "x.png", 1), "x.png"));
    CHECK(same(iv_neighbor(one, 2, "x.png", -1), "x.png"));
    const char *none[] = { "a.txt", "b" };
    CHECK(iv_neighbor(none, 2, "a.txt", 1) == NULL);
    CHECK(iv_neighbor(dir, 0, "A.jpg", 1) == NULL);
    const char *twin[] = { "a.png", "A.png" };   // differ only in case: still two steps
    CHECK(same(iv_neighbor(twin, 2, "A.png", 1), "a.png") && same(iv_neighbor(twin, 2, "a.png", 1), "A.png"));

    int x, y;
    iv_center(100, 50, 200, 100, &x, &y);
    CHECK(x == 50 && y == 25);
    iv_center(200, 100, 200, 100, &x, &y);
    CHECK(x == 0 && y == 0);
    iv_center(100, 50, 201, 101, &x, &y);
    CHECK(x == 50 && y == 25);
    iv_center(300, 200, 200, 100, &x, &y);
    CHECK(x == 0 && y == 0);

    if (failed == 0)
        printf("test_imgview: all passed\n");
    return failed != 0;
}
