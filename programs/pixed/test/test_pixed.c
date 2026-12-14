// Host test for the pixel editor's core (px_*.c).
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <zlib.h>

#include "px_fvb.h"
#include "px_image.h"
#include "px_runs.h"
#include "px_text.h"
#include "px_tools.h"
#include "px_undo.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static bool same(const px_image *a, const px_image *b)
{
    return a->w == b->w && a->h == b->h && a->transparent == b->transparent &&
           memcmp(a->pix, b->pix, (size_t)a->w * a->h) == 0;
}

static px_image make(int w, int h, int c)
{
    px_image im;
    if (px_image_init(&im, w, h, c) < 0) { puts("init failed"); exit(1); }
    return im;
}

static px_image copy(const px_image *a)
{
    px_image n = make(a->w, a->h, 0);
    memcpy(n.pix, a->pix, (size_t)a->w * a->h);
    n.transparent = a->transparent;
    return n;
}

static bool rect_is(px_rect r, int x, int y, int w, int h)
{
    return r.x == x && r.y == y && r.w == w && r.h == h;
}

static void test_image(void)
{
    px_image im;
    CHECK(px_image_init(&im, 1, 1, 0) == 0);
    CHECK(im.transparent == PX_NO_TRANSPARENT);
    px_image_free(&im);
    CHECK(px_image_init(&im, 640, 480, 15) == 0);
    CHECK(px_get(&im, 639, 479) == 15);
    CHECK(px_get(&im, 640, 0) == -1 && px_get(&im, -1, 0) == -1);
    px_set(&im, 640, 480, 3);   // outside: nothing
    px_image_free(&im);
    int bad[][3] = {{0, 5, 0}, {641, 1, 0}, {1, 481, 0}, {4, 4, 16}, {4, 4, -1}};
    for (int i = 0; i < 5; i++) {
        errno = 0;
        CHECK(px_image_init(&im, bad[i][0], bad[i][1], bad[i][2]) == -1 && errno == EINVAL);
    }
}

static void test_fvb(void)
{
    char err[100];
    px_image im, back;
    uint8_t *buf;
    size_t n;

    // Noise round trip (odd width): raw.
    im = make(13, 7, 0);
    srand(7);
    for (int i = 0; i < 13 * 7; i++) im.pix[i] = (uint8_t)(rand() % 16);
    im.transparent = 5;
    CHECK(px_fvb_encode(&im, &buf, &n) == 0);
    CHECK(buf[8] == 0 && n == 9 + 7 * 7 && buf[7] == 5);
    CHECK(px_fvb_decode(buf, n, &back, err, sizeof err) == 0 && same(&im, &back));
    px_image_free(&back);
    free(buf);

    // Flat: RLE; transparent 255 kept.
    px_image_free(&im);
    im = make(13, 7, 4);
    CHECK(px_fvb_encode(&im, &buf, &n) == 0);
    CHECK(buf[8] == 1 && buf[7] == 255);
    CHECK(px_fvb_decode(buf, n, &back, err, sizeof err) == 0 && same(&im, &back));
    px_image_free(&back);
    free(buf);
    px_image_free(&im);

    im = make(1, 1, 9);
    CHECK(px_fvb_encode(&im, &buf, &n) == 0 && n == 10 && buf[8] == 0);   // tie: raw
    CHECK(px_fvb_decode(buf, n, &back, err, sizeof err) == 0 && same(&im, &back));
    px_image_free(&back);
    free(buf);
    px_image_free(&im);

    im = make(640, 480, 2);
    CHECK(px_fvb_encode(&im, &buf, &n) == 0 && buf[8] == 1 && n == 9 + 480 * 40);
    CHECK(px_fvb_decode(buf, n, &back, err, sizeof err) == 0 && same(&im, &back));
    px_image_free(&back);
    free(buf);
    px_image_free(&im);

    // RLE splits 16 + 1 and stops at row ends.
    im = make(17, 2, 6);
    CHECK(px_fvb_encode(&im, &buf, &n) == 0 && buf[8] == 1);
    CHECK(n == 9 + 4 && buf[9] == 0xF6 && buf[10] == 0x06 && buf[11] == 0xF6 && buf[12] == 0x06);
    free(buf);
    px_image_free(&im);

    // Hand-written files.
    const uint8_t raw[] = {'F', 'B', 1, 3, 0, 2, 0, 255, 0, 0x12, 0x30, 0x45, 0x60};
    CHECK(px_fvb_decode(raw, sizeof raw, &back, err, sizeof err) == 0);
    CHECK(back.w == 3 && back.h == 2 && back.pix[0] == 1 && back.pix[1] == 2 && back.pix[2] == 3 &&
          back.pix[3] == 4 && back.pix[4] == 5 && back.pix[5] == 6);
    px_image_free(&back);
    const uint8_t rle[] = {'F', 'B', 1, 20, 0, 1, 0, 3, 1, 0xF7, 0x37};
    CHECK(px_fvb_decode(rle, sizeof rle, &back, err, sizeof err) == 0);
    CHECK(back.w == 20 && back.transparent == 3 && back.pix[0] == 7 && back.pix[19] == 7);
    px_image_free(&back);

    // Errors.
    struct { uint8_t b[16]; size_t n; const char *msg; } bads[] = {
        {{'F', 'X', 1, 1, 0, 1, 0, 255, 0, 0}, 10, "not an FVB file"},
        {{'F', 'B', 1, 1, 0}, 5, "not an FVB file"},
        {{'F', 'B', 2, 1, 0, 1, 0, 255, 0, 0}, 10, "FVB version 2 is not supported"},
        {{'F', 'B', 1, 1, 0, 1, 0, 255, 2, 0}, 10, "format 2 is not supported"},
        {{'F', 'B', 1, 1, 0, 1, 0, 16, 0, 0}, 10, "transparent color 16 is not valid"},
        {{'F', 'B', 1, 0, 0, 1, 0, 255, 0}, 9, "empty image"},
        {{'F', 'B', 1, 0x81, 2, 1, 0, 255, 0}, 9, "641x1 is over 640x480"},
        {{'F', 'B', 1, 1, 0, 0xE1, 1, 255, 0}, 9, "1x481 is over 640x480"},
        {{'F', 'B', 1, 3, 0, 2, 0, 255, 0, 0x12, 0x30, 0x45}, 12, "data too short"},
        {{'F', 'B', 1, 3, 0, 2, 0, 255, 0, 0x12, 0x30, 0x45, 0x60, 0}, 14, "extra data after the image"},
        {{'F', 'B', 1, 3, 0, 1, 0, 255, 1, 0x31}, 10, "an RLE run crosses a row"},
        {{'F', 'B', 1, 3, 0, 2, 0, 255, 1, 0x21}, 10, "data too short"},
        {{'F', 'B', 1, 3, 0, 1, 0, 255, 1, 0x21, 0x21}, 11, "extra data after the image"},
    };
    for (size_t i = 0; i < sizeof bads / sizeof bads[0]; i++) {
        px_image x = {0};
        err[0] = 0;
        int rc = px_fvb_decode(bads[i].b, bads[i].n, &x, err, sizeof err);
        if (rc != -1 || strcmp(err, bads[i].msg) != 0)
            printf("  case %zu: rc %d, \"%s\" (want \"%s\")\n", i, rc, err, bads[i].msg);
        CHECK(rc == -1 && strcmp(err, bads[i].msg) == 0 && x.pix == NULL);
    }
}

static void test_file(void)
{
    char path[] = "/tmp/pixed_test_XXXXXX", err[200];
    int fd = mkstemp(path);
    CHECK(fd >= 0);
    close(fd);
    px_image im = make(9, 5, 1), back;
    px_set(&im, 3, 3, 12);
    im.transparent = 1;
    CHECK(px_save(path, &im, err, sizeof err) == 0);
    CHECK(px_load(path, &back, err, sizeof err) == 0 && same(&im, &back));
    px_image_free(&back);
    px_image_free(&im);

    CHECK(px_load("/nonexistent/x.fvb", &back, err, sizeof err) == -1);
    CHECK(strcmp(err, strerror(ENOENT)) == 0);
    CHECK(px_save("/nonexistent/x.fvb", &back, err, sizeof err) == -1);

    // A file over the raw maximum is refused before it is read.
    fd = open(path, O_WRONLY | O_TRUNC);
    CHECK(ftruncate(fd, 9 + 320 * 480 + 1) == 0);
    close(fd);
    CHECK(px_load(path, &back, err, sizeof err) == -1 && strstr(err, "too big"));
    unlink(path);
}

static void test_gzip(void)
{
    char path[] = "/tmp/pixed_gz_XXXXXX", gzpath[64], err[200];
    int fd = mkstemp(path);
    CHECK(fd >= 0);
    close(fd);
    snprintf(gzpath, sizeof gzpath, "%s.fvb.gz", path);
    px_image im = make(9, 5, 1), back = make(2, 2, 3);
    px_set(&im, 3, 3, 12);
    im.transparent = 1;

    // Round trip; the name decides: a .gz name is gzipped.
    CHECK(px_save(gzpath, &im, err, sizeof err) == 0);
    FILE *f = fopen(gzpath, "rb");
    unsigned char magic[2] = { 0, 0 };
    CHECK(f && fread(magic, 1, 2, f) == 2 && magic[0] == 0x1f && magic[1] == 0x8b);
    if (f) fclose(f);
    CHECK(px_load(gzpath, &back, err, sizeof err) == 0 && same(&im, &back));
    px_image_free(&back);

    // A plain name is plain; a gzipped file under a plain name still loads.
    CHECK(px_save(path, &im, err, sizeof err) == 0);
    f = fopen(path, "rb");
    CHECK(f && fread(magic, 1, 2, f) == 2 && magic[0] == 'F' && magic[1] == 'B');
    if (f) fclose(f);
    CHECK(rename(gzpath, path) == 0);
    CHECK(px_load(path, &back, err, sizeof err) == 0 && same(&im, &back));
    px_image_free(&back);
    px_image_free(&im);

    // A truncated gzip is refused with a reason, and the image is untouched.
    im = make(9, 5, 1);
    CHECK(px_save(gzpath, &im, err, sizeof err) == 0);
    fd = open(gzpath, O_RDWR);
    off_t size = lseek(fd, 0, SEEK_END);
    CHECK(size > 4 && ftruncate(fd, size / 2) == 0);
    close(fd);
    back = make(2, 2, 3);
    CHECK(px_load(gzpath, &back, err, sizeof err) == -1 && err[0] != '\0');
    CHECK(back.w == 2 && back.h == 2);
    px_image_free(&back);
    px_image_free(&im);

    // A gzip that inflates past the raw maximum is refused.
    gzFile gz = gzopen(gzpath, "wb");
    CHECK(gz != NULL);
    static unsigned char zeros[4096];
    for (int i = 0; gz && i < 40; i++)   // 160 KB: over the 153609-byte maximum
        CHECK(gzwrite(gz, zeros, sizeof zeros) == (int)sizeof zeros);
    if (gz) gzclose(gz);
    CHECK(px_load(gzpath, &back, err, sizeof err) == -1 && strstr(err, "too big"));

    unlink(path);
    unlink(gzpath);
}

static void test_line_rect(void)
{
    px_image im = make(10, 10, 0);
    px_rect r = px_line(&im, 1, 2, 7, 2, 5);
    CHECK(rect_is(r, 1, 2, 7, 1) && px_get(&im, 1, 2) == 5 && px_get(&im, 7, 2) == 5 && px_get(&im, 8, 2) == 0);
    r = px_line(&im, 3, 3, 3, 8, 6);
    CHECK(rect_is(r, 3, 3, 1, 6) && px_get(&im, 3, 8) == 6);
    r = px_line(&im, 0, 9, 9, 0, 7);   // diagonal
    CHECK(rect_is(r, 0, 0, 10, 10) && px_get(&im, 4, 5) == 7 && px_get(&im, 0, 9) == 7 && px_get(&im, 9, 0) == 7);
    r = px_line(&im, 8, 0, 9, 9, 8);   // steep: one pixel a row
    int n = 0;
    for (int y = 0; y < 10; y++) for (int x = 8; x < 10; x++) n += px_get(&im, x, y) == 8;
    CHECK(rect_is(r, 8, 0, 2, 10) && n >= 10);
    r = px_line(&im, 5, 5, 5, 5, 9);
    CHECK(rect_is(r, 5, 5, 1, 1) && px_get(&im, 5, 5) == 9);
    r = px_line(&im, -5, 0, 4, 0, 3);   // partly outside
    CHECK(rect_is(r, 0, 0, 5, 1));
    r = px_line(&im, -9, -9, -1, -1, 3);
    CHECK(r.w == 0);
    px_image_free(&im);

    im = make(10, 10, 0);
    r = px_rectangle(&im, 2, 2, 6, 5, 4, false);
    CHECK(rect_is(r, 2, 2, 5, 4) && px_get(&im, 2, 2) == 4 && px_get(&im, 6, 5) == 4 && px_get(&im, 4, 3) == 0);
    r = px_rectangle(&im, 8, 8, 1, 6, 9, true);   // reversed corners
    CHECK(rect_is(r, 1, 6, 8, 3) && px_get(&im, 4, 7) == 9 && px_get(&im, 1, 6) == 9);
    r = px_rectangle(&im, 0, 0, 0, 9, 2, false);   // 1 wide
    CHECK(rect_is(r, 0, 0, 1, 10) && px_get(&im, 0, 5) == 2 && px_get(&im, 1, 5) == 0);
    r = px_rectangle(&im, 8, 8, 20, 20, 3, true);   // clipped
    CHECK(rect_is(r, 8, 8, 2, 2) && px_get(&im, 9, 9) == 3);
    r = px_rectangle(&im, -3, 0, -1, 4, 3, true);
    CHECK(r.w == 0);
    px_image_free(&im);
}

static void test_fill(void)
{
    px_image im = make(8, 8, 0);
    px_rectangle(&im, 2, 2, 5, 5, 1, false);   // a ring
    px_rect r = px_fill(&im, 3, 3, 7);
    CHECK(rect_is(r, 3, 3, 2, 2) && px_get(&im, 4, 4) == 7 && px_get(&im, 0, 0) == 0 && px_get(&im, 2, 2) == 1);
    r = px_fill(&im, 3, 3, 7);   // same color
    CHECK(r.w == 0);
    r = px_fill(&im, 9, 0, 7);
    CHECK(r.w == 0);
    px_image_free(&im);

    // Diagonal gaps are not crossed (4-connected).
    im = make(4, 4, 0);
    for (int i = 0; i < 4; i++) px_set(&im, i, 3 - i, 1);   // anti-diagonal wall
    r = px_fill(&im, 0, 0, 5);
    CHECK(px_get(&im, 0, 0) == 5);
    CHECK(px_get(&im, 3, 3) == 0 && px_get(&im, 0, 3) == 1);
    px_image_free(&im);

    // A zigzag maze stresses the stack; the whole image in one go.
    im = make(640, 480, 0);
    r = px_fill(&im, 0, 0, 3);
    CHECK(rect_is(r, 0, 0, 640, 480) && px_get(&im, 639, 479) == 3);
    px_image_free(&im);
    im = make(300, 300, 0);   // vertical walls with gaps alternating: a serpentine
    for (int x = 1; x < 300; x += 2)
        for (int y = 0; y < 300; y++)
            if (y != (x / 2 % 2 ? 0 : 299)) px_set(&im, x, y, 1);
    r = px_fill(&im, 0, 0, 2);
    CHECK(px_get(&im, 298, 0) == 2 || px_get(&im, 298, 299) == 2);
    px_image_free(&im);
}

static void test_flip_canvas(void)
{
    px_image im = make(5, 3, 0), orig;
    for (int i = 0; i < 15; i++) im.pix[i] = (uint8_t)i;
    orig = copy(&im);
    px_flip(&im, true);
    CHECK(px_get(&im, 0, 0) == 4 && px_get(&im, 4, 0) == 0 && px_get(&im, 2, 1) == 7);
    px_flip(&im, true);
    CHECK(same(&im, &orig));
    px_flip(&im, false);
    CHECK(px_get(&im, 0, 0) == 10 && px_get(&im, 0, 2) == 0 && px_get(&im, 3, 1) == 8);
    px_flip(&im, false);
    CHECK(same(&im, &orig));

    CHECK(px_canvas_size(&im, 7, 4, 9) == 0 && im.w == 7 && im.h == 4);
    CHECK(px_get(&im, 4, 2) == 14 && px_get(&im, 5, 0) == 9 && px_get(&im, 0, 3) == 9);
    CHECK(px_canvas_size(&im, 2, 2, 9) == 0 && px_get(&im, 1, 1) == 6 && im.pix[2] == 5);
    px_image keep = copy(&im);
    errno = 0;
    CHECK(px_canvas_size(&im, 0, 5, 0) == -1 && errno == EINVAL && same(&im, &keep));
    CHECK(px_canvas_size(&im, 641, 5, 0) == -1 && same(&im, &keep));
    CHECK(px_canvas_size(&im, 5, 481, 0) == -1 && same(&im, &keep));
    px_image_free(&keep);
    px_image_free(&im);
    px_image_free(&orig);
}

static void test_undo(void)
{
    px_undo *u = px_undo_new();
    px_image im = make(8, 8, 0);
    CHECK(!px_undo_can_undo(u) && px_undo_undo(u, &im).w == 0 && px_undo_redo(u, &im).w == 0);

    px_image s0 = copy(&im);
    px_rect r = px_line(&im, 0, 0, 7, 7, 3);
    CHECK(px_undo_pixels(u, &s0, r) == 0);
    px_image s1 = copy(&im);
    r = px_rectangle(&im, 1, 4, 5, 6, 8, true);
    CHECK(px_undo_pixels(u, &s1, r) == 0);
    px_image s2 = copy(&im);
    r = px_fill(&im, 7, 0, 12);
    CHECK(px_undo_pixels(u, &s2, r) == 0);
    px_image s3 = copy(&im);

    CHECK(px_undo_can_undo(u) && !px_undo_can_redo(u));
    r = px_undo_undo(u, &im);
    CHECK(r.w > 0 && same(&im, &s2));
    px_undo_undo(u, &im);
    CHECK(same(&im, &s1));
    px_undo_undo(u, &im);
    CHECK(same(&im, &s0) && !px_undo_can_undo(u) && px_undo_can_redo(u));
    px_undo_redo(u, &im);
    CHECK(same(&im, &s1));
    px_undo_redo(u, &im);
    px_undo_redo(u, &im);
    CHECK(same(&im, &s3) && !px_undo_can_redo(u));

    // A new edit after undo drops redo.
    px_undo_undo(u, &im);
    px_image before = copy(&im);
    r = px_line(&im, 0, 7, 3, 7, 1);
    px_undo_pixels(u, &before, r);
    CHECK(!px_undo_can_redo(u));
    px_image_free(&before);

    // Flip and transparency steps.
    px_image pre = copy(&im);
    px_flip(&im, true);
    px_undo_flip(u, true);
    px_undo_undo(u, &im);
    CHECK(same(&im, &pre));
    px_undo_redo(u, &im);
    px_flip(&pre, true);
    CHECK(same(&im, &pre));
    px_undo_undo(u, &im);
    px_flip(&pre, true);
    uint8_t old = im.transparent;
    im.transparent = 4;
    px_undo_transparent(u, old);
    px_undo_undo(u, &im);
    CHECK(im.transparent == old);
    px_undo_redo(u, &im);
    CHECK(im.transparent == 4);
    px_undo_undo(u, &im);
    px_image_free(&pre);

    // Canvas grow, then undo and redo.
    px_image base = copy(&im);
    px_image bf = copy(&im);
    px_canvas_size(&im, 12, 10, 5);
    CHECK(px_undo_canvas(u, &bf, 12, 10, 5) == 0);
    px_image grown = copy(&im);
    r = px_undo_undo(u, &im);
    CHECK(same(&im, &base) && r.w == 8);
    px_undo_redo(u, &im);
    CHECK(same(&im, &grown));
    px_undo_undo(u, &im);
    px_image_free(&bf);
    px_image_free(&grown);

    // Canvas shrink: the cut pixels come back.
    bf = copy(&im);
    px_canvas_size(&im, 3, 5, 0);
    px_undo_canvas(u, &bf, 3, 5, 0);
    px_image shrunk = copy(&im);
    px_undo_undo(u, &im);
    CHECK(same(&im, &base));
    px_undo_redo(u, &im);
    CHECK(same(&im, &shrunk));
    px_undo_undo(u, &im);
    CHECK(same(&im, &base));
    px_image_free(&bf);
    px_image_free(&shrunk);

    // Mixed: wider and shorter.
    bf = copy(&im);
    px_canvas_size(&im, 11, 4, 2);
    px_undo_canvas(u, &bf, 11, 4, 2);
    shrunk = copy(&im);
    px_undo_undo(u, &im);
    CHECK(same(&im, &base));
    px_undo_redo(u, &im);
    CHECK(same(&im, &shrunk));
    px_image_free(&bf);
    px_image_free(&shrunk);
    px_image_free(&base);

    px_undo_clear(u);
    CHECK(!px_undo_can_undo(u) && !px_undo_can_redo(u));
    px_image_free(&im);
    px_image_free(&s0); px_image_free(&s1); px_image_free(&s2); px_image_free(&s3);

    // 101 steps: the oldest is gone, 100 undos possible.
    im = make(4, 4, 0);
    for (int i = 0; i < 101; i++) {
        px_image b = copy(&im);
        px_set(&im, i % 4, 0, (i % 15) + 1);
        px_undo_pixels(u, &b, (px_rect){i % 4, 0, 1, 1});
        px_image_free(&b);
    }
    int count = 0;
    while (px_undo_can_undo(u)) { px_undo_undo(u, &im); count++; }
    CHECK(count == 100);
    px_image_free(&im);
    px_undo_clear(u);

    // Over 1 MB: full-image steps of 640x480 (150 KB packed) keep the newest
    // and evict older ones.
    im = make(640, 480, 0);
    for (int i = 0; i < 10; i++) {
        px_image b = copy(&im);
        px_rect all = px_rectangle(&im, 0, 0, 639, 479, i + 1, true);
        px_undo_pixels(u, &b, all);
        px_image_free(&b);
    }
    count = 0;
    while (px_undo_can_undo(u)) { px_undo_undo(u, &im); count++; }
    CHECK(count == 6);   // 6 * 153600 <= 1 MB < 7 * 153600
    px_image_free(&im);
    px_undo_clear(u);
    im = make(640, 480, 0);
    px_undo_free(u);
    px_image_free(&im);
}

static void test_text(void)
{
    int w = 0, h = 0;
    CHECK(px_parse_size("32x32", &w, &h) == 0 && w == 32 && h == 32);
    CHECK(px_parse_size("1X1", &w, &h) == 0 && w == 1 && h == 1);
    CHECK(px_parse_size(" 640 x 480 ", &w, &h) == 0 && w == 640 && h == 480);
    const char *bad[] = {"0x5", "641x1", "1x481", "32", "x32", "32x", "a x b", "32x32x", "", "99999999999x1"};
    for (int i = 0; i < 10; i++)
        CHECK(px_parse_size(bad[i], &w, &h) == -1);
    CHECK(px_fit_zoom(32, 32, 400, 300) == 8);
    CHECK(px_fit_zoom(640, 480, 400, 300) == 1);
    CHECK(px_fit_zoom(1, 1, 400, 300) == 16);
    CHECK(px_fit_zoom(32, 32, 32, 32) == 1);

    char s[80];
    px_status(s, sizeof s, 12, 7, 9, 32, 32, 8);
    CHECK(strcmp(s, "12, 7 | color 9 | 32x32 | 8x") == 0);
    px_status(s, sizeof s, -1, -1, 0, 32, 32, 8);
    CHECK(strcmp(s, "  | 32x32 | 8x") == 0);
    px_title(s, sizeof s, "/sd/pics/cat.fvb", false);
    CHECK(strcmp(s, "cat.fvb - Pixel Editor") == 0);
    px_title(s, sizeof s, "cat.fvb", true);
    CHECK(strcmp(s, "*cat.fvb - Pixel Editor") == 0);
    px_title(s, sizeof s, NULL, true);
    CHECK(strcmp(s, "*Untitled - Pixel Editor") == 0);
    px_title(s, sizeof s, "", false);
    CHECK(strcmp(s, "Untitled - Pixel Editor") == 0);
}

typedef struct { int n; int x[16], len[16], color[16]; } runs_out;

static void collect(void *user, int x, int len, int color)
{
    runs_out *o = user;
    if (o->n < 16) {
        o->x[o->n] = x; o->len[o->n] = len; o->color[o->n] = color;
    }
    o->n++;
}

static void test_runs(void)
{
    const uint8_t row[] = { 3, 3, 3, 5, 7, 7, 7, 7, 3 };
    runs_out o = { 0 };
    px_row_runs(row, 9, PX_NO_TRANSPARENT, collect, &o);
    CHECK(o.n == 4);
    CHECK(o.x[0] == 0 && o.len[0] == 3 && o.color[0] == 3);
    CHECK(o.x[1] == 3 && o.len[1] == 1 && o.color[1] == 5);
    CHECK(o.x[2] == 4 && o.len[2] == 4 && o.color[2] == 7);
    CHECK(o.x[3] == 8 && o.len[3] == 1 && o.color[3] == 3);
    o = (runs_out){ 0 };
    px_row_runs(row, 9, 7, collect, &o);                 // 7 is transparent: reported as -1
    CHECK(o.n == 4 && o.color[2] == -1 && o.len[2] == 4 && o.color[1] == 5);
    o = (runs_out){ 0 };
    px_row_runs(row, 0, 7, collect, &o);
    CHECK(o.n == 0);
}

int main(void)
{
    test_runs();
    test_image();
    test_fvb();
    test_file();
    test_gzip();
    test_line_rect();
    test_fill();
    test_flip_canvas();
    test_undo();
    test_text();
    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
