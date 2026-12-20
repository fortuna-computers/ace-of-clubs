#include "art.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

static int failed;

#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failed++; } } while (0)

struct run { int x, y, len, color; };
struct runs { struct run r[32]; int n; };

static void collect(void *ctx, int x, int y, int len, uint8_t color)
{
    struct runs *rs = ctx;
    rs->r[rs->n++] = (struct run){ x, y, len, color };
}

// 3x2: red(1), ink, transparent / transparent, ink, ink
static const uint8_t px32[] = { 1, ART_INK, ART_TRANSPARENT, ART_TRANSPARENT, ART_INK, ART_INK };
static const art_image img32 = { 3, 2, px32 };

static void test_fvb(void)
{
    uint8_t buf[64];
    int n = art_fvb(&img32, 5, buf, sizeof buf);
    CHECK(n == 9 + 2 * 2);                       // odd width: 2 bytes per row
    CHECK(n == (int)art_fvb_size(&img32));
    CHECK(memcmp(buf, "FB\1\3\0\2\0", 7) == 0);
    CHECK(buf[7] == 0);                          // 0 is free: the picture has 1 and 5
    CHECK(buf[8] == 0);
    CHECK(buf[9] == 0x15 && buf[10] == 0x00);    // 1,5 / 0 (transparent), padding
    CHECK(buf[11] == 0x05 && buf[12] == 0x50);   // 0,5 / 5, padding
}

static void test_transparent_avoids_used(void)
{
    static const uint8_t px[] = { 0, 1, 2, ART_TRANSPARENT };
    art_image img = { 4, 1, px };
    uint8_t buf[32];
    CHECK(art_fvb(&img, 0, buf, sizeof buf) == 9 + 2);
    CHECK(buf[7] == 3);                          // 0-2 are drawn
    static const uint8_t ink[] = { ART_INK, ART_TRANSPARENT };
    img = (art_image){ 2, 1, ink };
    CHECK(art_fvb(&img, 0, buf, sizeof buf) == 9 + 1);
    CHECK(buf[7] == 1 && buf[9] == 0x01);        // ink 0 is drawn, so 1 is transparent
}

static void test_no_transparent(void)
{
    static const uint8_t px[] = { 0, 1 };
    art_image img = { 2, 1, px };
    uint8_t buf[16];
    CHECK(art_fvb(&img, 0, buf, sizeof buf) == 10);
    CHECK(buf[7] == 255);
}

static void test_errors(void)
{
    uint8_t buf[64];
    errno = 0;
    CHECK(art_fvb(&img32, 5, buf, 12) == -1 && errno == ENOSPC);
    errno = 0;
    CHECK(art_fvb(&img32, 16, buf, sizeof buf) == -1 && errno == EINVAL);
    uint8_t all[16 + 1];
    for (int i = 0; i < 16; i++)
        all[i] = (uint8_t)i;
    all[16] = ART_TRANSPARENT;
    art_image full = { 17, 1, all };
    uint8_t big[64];
    errno = 0;
    CHECK(art_fvb(&full, 0, big, sizeof big) == -1 && errno == EINVAL);   // no free index
}

static void test_runs(void)
{
    struct runs rs = { .n = 0 };
    art_runs(&img32, 9, collect, &rs);
    CHECK(rs.n == 3);
    CHECK(rs.r[0].x == 0 && rs.r[0].y == 0 && rs.r[0].len == 1 && rs.r[0].color == 1);
    CHECK(rs.r[1].x == 1 && rs.r[1].y == 0 && rs.r[1].len == 1 && rs.r[1].color == 9);
    CHECK(rs.r[2].x == 1 && rs.r[2].y == 1 && rs.r[2].len == 2 && rs.r[2].color == 9);
    static const uint8_t px[] = { 3, 3, 3, ART_INK, 4, ART_TRANSPARENT, 4, 4 };
    art_image img = { 8, 1, px };
    rs.n = 0;
    art_runs(&img, 3, collect, &rs);   // ink and the color 3 beside it join one run
    CHECK(rs.n == 3);
    CHECK(rs.r[0].x == 0 && rs.r[0].len == 4 && rs.r[0].color == 3);
    CHECK(rs.r[1].x == 4 && rs.r[1].len == 1 && rs.r[1].color == 4);
    CHECK(rs.r[2].x == 6 && rs.r[2].len == 2 && rs.r[2].color == 4);
}

int main(void)
{
    test_fvb();
    test_transparent_avoids_used();
    test_no_transparent();
    test_errors();
    test_runs();
    if (failed == 0)
        printf("test_art: ok\n");
    return failed != 0;
}
