// Host tests of the image library (sdk/image/). Fixtures: programs/tests/img.* and
// sdk/image/test/alpha.png; the rest is built in memory.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "image.h"
#include "image_priv.h"

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failed++; } } while (0)

// A fixture, by path relative to FIX_DIR (programs/tests).
static unsigned char *slurp(const char *name, size_t *n)
{
    char path[256];
    snprintf(path, sizeof path, "%s/%s", FIX_DIR, name);
    FILE *f = fopen(path, "rb");
    if (!f) {
        printf("FAIL: cannot open %s\n", path);
        failed++;
        *n = 0;
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    *n = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *b = malloc(*n);
    if (fread(b, 1, *n, f) != *n)
        *n = 0;
    fclose(f);
    return b;
}

static img_rgb solid(int w, int h, int r, int g, int b)
{
    img_rgb im = {w, h, malloc((size_t)w * h * 3)};
    for (int i = 0; i < w * h; i++) {
        im.rgb[i * 3] = r;
        im.rgb[i * 3 + 1] = g;
        im.rgb[i * 3 + 2] = b;
    }
    return im;
}

// FVB bytes to palette indices (via the private decoder).
static unsigned char *indices(void *fvb, size_t n, int *w, int *h)
{
    int tr;
    unsigned char *idx = NULL;
    if (img__fvb_decode(fvb, n, w, h, &tr, &idx) < 0)
        return NULL;
    return idx;
}

static void test_fixtures(void)
{
    const char *names[] = {"img.png", "img.jpg", "imgp.jpg", "img.gif", "img.bmp"};
    for (int i = 0; i < 5; i++) {
        size_t n;
        unsigned char *d = slurp(names[i], &n);
        int w = 0, h = 0;
        CHECK(img_info(d, n, &w, &h) == 0 && w == 64 && h == 48);
        img_rgb im;
        CHECK(img_decode(d, n, 0, &im) == 0 && im.w == 64 && im.h == 48);
        if (i == 0) { // known pixels of img.png (the PNG is lossless)
            const unsigned char *p = im.rgb;
            CHECK(p[0] == 2 && p[1] == 253 && p[2] == 128);
            p = im.rgb + (24 * 64 + 16) * 3;
            CHECK(p[0] == 220 && p[1] == 30 && p[2] == 30);
            p = im.rgb + (24 * 64 + 45) * 3;
            CHECK(p[0] == 30 && p[1] == 30 && p[2] == 220);
        }
        img_rgb_free(&im);
        free(d);
    }
}

static void test_errors(void)
{
    // A 1025 x 1024 BMP header with no pixels: refused from the header.
    unsigned char bmp[54] = {'B', 'M'};
    bmp[10] = 54;
    bmp[14] = 40;
    bmp[18] = 1025 & 255;
    bmp[19] = 1025 >> 8;
    bmp[22] = 1024 & 255;
    bmp[23] = 1024 >> 8;
    bmp[26] = 1;
    bmp[28] = 24;
    img_rgb im;
    int w, h;
    CHECK(img_info(bmp, sizeof bmp, &w, &h) == 0 && w == 1025 && h == 1024);
    errno = 0;
    CHECK(img_decode(bmp, sizeof bmp, 0, &im) == -1 && errno == EFBIG);

    size_t n;
    unsigned char *png = slurp("img.png", &n);
    errno = 0;
    CHECK(img_decode(png, n / 2, 0, &im) == -1 && errno == EINVAL);
    errno = 0;
    CHECK(img_decode(png, n, 16, &im) == -1 && errno == EINVAL);
    const char *text = "this is not an image\n";
    errno = 0;
    CHECK(img_info(text, strlen(text), &w, &h) == -1 && errno == EINVAL);
    errno = 0;
    CHECK(img_decode(text, strlen(text), 0, &im) == -1 && errno == EINVAL);
    errno = 0;
    CHECK(img_info(text, 0, &w, &h) == -1 && errno == EINVAL);
    free(png);
}

static void test_alpha(void)
{
    size_t n;
    unsigned char *d = slurp("../../sdk/image/test/alpha.png", &n);
    img_rgb im;
    CHECK(img_decode(d, n, 15, &im) == 0 && im.w == 2 && im.h == 1);
    CHECK(im.rgb[0] == 255 && im.rgb[1] == 0 && im.rgb[2] == 0);
    CHECK(memcmp(im.rgb + 3, img_palette[15], 3) == 0);
    img_rgb_free(&im);
    CHECK(img_decode(d, n, 4, &im) == 0 && memcmp(im.rgb + 3, img_palette[4], 3) == 0);
    img_rgb_free(&im);
    free(d);
}

static void test_palette(void)
{
    for (int d = 0; d < 3; d++)
        for (int k = 0; k < 16; k++) {
            img_rgb im = solid(8, 8, img_palette[k][0], img_palette[k][1], img_palette[k][2]);
            void *fvb;
            size_t n;
            int w, h;
            CHECK(img_to_fvb(&im, d, &fvb, &n) == 0);
            unsigned char *idx = indices(fvb, n, &w, &h);
            int same = idx != NULL;
            for (int i = 0; idx && i < 64; i++)
                same &= idx[i] == k;
            if (!same)
                printf("  color %d dither %d\n", k, d);
            CHECK(same);
            free(idx);
            free(fvb);
            free(im.rgb);
        }
}

static double mean_luma(const unsigned char *idx, int cnt)
{
    double s = 0;
    for (int i = 0; i < cnt; i++)
        s += 0.299 * img_palette[idx[i]][0] + 0.587 * img_palette[idx[i]][1] + 0.114 * img_palette[idx[i]][2];
    return s / cnt;
}

static void test_dither(void)
{
    img_rgb im = solid(16, 16, 128, 128, 128);
    for (int d = 0; d < 3; d++) {
        void *fvb, *fvb2;
        size_t n, n2;
        int w, h, kinds = 0, seen[16] = {0};
        CHECK(img_to_fvb(&im, d, &fvb, &n) == 0);
        unsigned char *idx = indices(fvb, n, &w, &h);
        for (int i = 0; idx && i < 256; i++)
            if (!seen[idx[i]]++)
                kinds++;
        if (d == IMG_DITHER_NONE)
            CHECK(kinds == 1);
        else {
            CHECK(kinds > 1);
            double err = mean_luma(idx, 256) - 128;
            if (err >= 12.8 || err <= -12.8)
                printf("  dither %d: luminance off by %.1f\n", d, err);
            CHECK(err < 12.8 && err > -12.8);
        }
        CHECK(img_to_fvb(&im, d, &fvb2, &n2) == 0 && n == n2 && memcmp(fvb, fvb2, n) == 0);
        free(idx);
        free(fvb);
        free(fvb2);
    }
    free(im.rgb);
}

static void test_fit(void)
{
    img_rgb a = solid(64, 48, 10, 20, 30), o;
    CHECK(img_fit(&a, 32, 32, &o) == 0 && o.w == 32 && o.h == 24);
    CHECK(o.rgb[0] == 10 && o.rgb[1] == 20 && o.rgb[2] == 30);
    img_rgb_free(&o);
    CHECK(img_fit(&a, 100, 100, &o) == 0 && o.w == 64 && o.h == 48 && memcmp(o.rgb, a.rgb, 64 * 48 * 3) == 0);
    img_rgb_free(&o);
    errno = 0;
    CHECK(img_fit(&a, 0, 10, &o) == -1 && errno == EINVAL);
    free(a.rgb);
    img_rgb row = solid(1000, 1, 0, 0, 0);
    CHECK(img_fit(&row, 10, 10, &o) == 0 && o.w == 10 && o.h == 1);
    img_rgb_free(&o);
    free(row.rgb);
    img_rgb col = solid(1, 1000, 0, 0, 0);
    CHECK(img_fit(&col, 10, 10, &o) == 0 && o.w == 1 && o.h == 10);
    img_rgb_free(&o);
    free(col.rgb);
    unsigned char chk[12] = {0, 0, 0, 255, 255, 255, 255, 255, 255, 0, 0, 0};
    img_rgb c = {2, 2, chk};
    CHECK(img_fit(&c, 1, 1, &o) == 0 && o.w == 1 && o.h == 1 && o.rgb[0] >= 127 && o.rgb[0] <= 128);
    img_rgb_free(&o);
    // 3 -> 2 columns: the middle pixel is shared half and half.
    unsigned char t[9] = {0, 0, 0, 90, 90, 90, 180, 180, 180};
    img_rgb t3 = {3, 1, t};
    CHECK(img_fit(&t3, 2, 1, &o) == 0 && o.w == 2 && o.rgb[0] == 30 && o.rgb[3] == 150);
    img_rgb_free(&o);
}

static void test_fvb(void)
{
    void *fvb;
    size_t n;
    int w, h;
    img_rgb s = solid(64, 48, 255, 0, 0);
    CHECK(img_to_fvb(&s, IMG_DITHER_NONE, &fvb, &n) == 0);
    CHECK(((unsigned char *)fvb)[8] == 1 && n < 9 + 32 * 48); // RLE, smaller than raw
    unsigned char *idx = indices(fvb, n, &w, &h);
    CHECK(idx && w == 64 && h == 48 && idx[0] == 8 && idx[64 * 48 - 1] == 8);
    free(idx);
    free(fvb);
    free(s.rgb);

    // Noise (another color at every pixel) is raw; an odd width pads each row.
    img_rgb nz = solid(63, 5, 0, 0, 0);
    for (int i = 0; i < 63 * 5; i++)
        memcpy(nz.rgb + i * 3, img_palette[(i * 7 + i / 63) % 16], 3);
    CHECK(img_to_fvb(&nz, IMG_DITHER_NONE, &fvb, &n) == 0);
    CHECK(((unsigned char *)fvb)[8] == 0 && n == 9 + 32 * 5);
    idx = indices(fvb, n, &w, &h);
    int ok = idx != NULL && w == 63 && h == 5;
    for (int i = 0; ok && i < 63 * 5; i++)
        ok &= idx[i] == (i * 7 + i / 63) % 16;
    CHECK(ok);
    free(idx);
    free(fvb);
    free(nz.rgb);

    // Width 20, two rows of one color: runs of 16 + 4 per row, never crossing rows.
    img_rgb r = solid(20, 2, 0, 0, 194);
    CHECK(img_to_fvb(&r, IMG_DITHER_NONE, &fvb, &n) == 0);
    CHECK(n == 9 + 4 && ((unsigned char *)fvb)[8] == 1);
    idx = indices(fvb, n, &w, &h);
    CHECK(idx && idx[39] == 1);
    free(idx);
    // A truncated FVB is refused.
    errno = 0;
    CHECK(img__fvb_decode(fvb, n - 1, &w, &h, &(int){0}, &idx) == -1 && errno == EINVAL);
    free(fvb);
    free(r.rgb);
}

static void test_convert(void)
{
    size_t n;
    unsigned char *d = slurp("img.png", &n);
    void *fvb, *fvb2;
    size_t fn, fn2;
    int w, h;
    CHECK(img_convert(d, n, 32, 32, 0, IMG_DITHER_FS, &fvb, &fn, &w, &h) == 0 && w == 32 && h == 24);
    // An FVB that fits comes back unchanged; a too-big one is scaled.
    CHECK(img_convert(fvb, fn, 32, 24, 0, IMG_DITHER_FS, &fvb2, &fn2, &w, &h) == 0 && fn2 == fn &&
          memcmp(fvb, fvb2, fn) == 0 && w == 32 && h == 24);
    free(fvb2);
    CHECK(img_convert(fvb, fn, 16, 16, 0, IMG_DITHER_FS, &fvb2, &fn2, &w, &h) == 0 && w == 16 && h == 12);
    free(fvb2);
    free(fvb);
    CHECK(img_convert(d, n, 64, 48, 0, IMG_DITHER_ORDERED, &fvb, &fn, NULL, NULL) == 0);
    free(fvb);
    errno = 0;
    CHECK(img_convert(d, n, 0, 5, 0, IMG_DITHER_FS, &fvb, &fn, NULL, NULL) == -1 && errno == EINVAL);
    free(d);
    d = slurp("big.jpg", &n);
    CHECK(img_convert(d, n, 320, 240, 0, IMG_DITHER_FS, &fvb, &fn, &w, &h) == 0 && w == 320 && h == 240);
    free(fvb);
    free(d);
}

// A fixture from sdk/image/test/.
static unsigned char *slurp_local(const char *name, size_t *n)
{
    char rel[128];
    snprintf(rel, sizeof rel, "../../sdk/image/test/%s", name);
    return slurp(rel, n);
}

static void test_decode_fit(void)
{
    size_t n;
    unsigned char *big = slurp("big.jpg", &n); // 800x600 baseline
    img_rgb im;
    CHECK(img_decode_fit(big, n, 200, 150, 0, &im) == 0 && im.w == 200 && im.h == 150);
    img_rgb_free(&im);
    CHECK(img_decode_fit(big, n, 201, 150, 0, &im) == 0 && im.w == 400 && im.h == 300);
    img_rgb_free(&im);
    CHECK(img_decode_fit(big, n, 100, 75, 0, &im) == 0 && im.w == 100 && im.h == 75);
    img_rgb_free(&im);
    CHECK(img_decode_fit(big, n, 1, 1, 0, &im) == 0 && im.w == 100 && im.h == 75); // 1/8 is the smallest
    img_rgb_free(&im);
    CHECK(img_decode_fit(big, n, 800, 600, 0, &im) == 0 && im.w == 800 && im.h == 600);
    img_rgb_free(&im);
    CHECK(img_decode_fit(big, n, 900, 900, 0, &im) == 0 && im.w == 800 && im.h == 600); // never enlarged
    img_rgb_free(&im);
    // A 4:3 picture in a 3:4 box: covers the box in both directions.
    CHECK(img_decode_fit(big, n, 300, 400, 0, &im) == 0 && im.w >= 300 && im.h >= 400);
    img_rgb_free(&im);
    // The colors of the scaled decode are those of the full decode, shrunk.
    img_rgb full, half, ref;
    CHECK(img_decode_fit(big, n, 800, 600, 0, &full) == 0 && img_decode_fit(big, n, 400, 300, 0, &half) == 0);
    CHECK(img_fit(&full, 400, 300, &ref) == 0 && ref.w == 400 && ref.h == 300);
    long long diff = 0;
    for (int i = 0; i < 400 * 300 * 3; i++)
        diff += abs(half.rgb[i] - ref.rgb[i]);
    CHECK(diff / (400 * 300 * 3) < 12);
    img_rgb_free(&full);
    img_rgb_free(&half);
    img_rgb_free(&ref);
    // Bad arguments.
    errno = 0;
    CHECK(img_decode_fit(big, n, 0, 10, 0, &im) == -1 && errno == EINVAL);
    errno = 0;
    CHECK(img_decode_fit(big, n, 10, -1, 0, &im) == -1 && errno == EINVAL);
    errno = 0;
    CHECK(img_decode_fit(big, n, 10, 10, 16, &im) == -1 && errno == EINVAL);
    errno = 0;
    CHECK(img_decode_fit(big, n / 2, 10, 10, 0, &im) == -1 && errno == EINVAL);
    free(big);

    // Grayscale baseline.
    unsigned char *gray = slurp_local("gray.jpg", &n);
    CHECK(img_decode_fit(gray, n, 400, 300, 0, &im) == 0 && im.w == 400 && im.h == 300);
    CHECK(abs(im.rgb[0] - im.rgb[1]) < 9 && abs(im.rgb[0] - im.rgb[2]) < 9);
    img_rgb_free(&im);
    free(gray);

    // Progressive: over the threshold 1/8 whatever the minimum, under it full size.
    unsigned char *prog = slurp_local("prog.jpg", &n);
    CHECK(img_decode_fit(prog, n, 800, 600, 0, &im) == 0 && im.w == 100 && im.h == 75);
    img_rgb_free(&im);
    CHECK(img_decode_fit(prog, n, 10, 10, 0, &im) == 0 && im.w == 100 && im.h == 75);
    img_rgb_free(&im);
    free(prog);
    unsigned char *ps = slurp_local("prog_small.jpg", &n);
    CHECK(img_decode_fit(ps, n, 10, 10, 0, &im) == 0 && im.w == 300 && im.h == 200);
    img_rgb_free(&im);
    free(ps);

    // Over the source limit: refused from the header (a crafted SOF0 of 8000 x 8000 = 64 MP).
    unsigned char hdr[] = {0xFF, 0xD8, 0xFF, 0xC0, 0, 11, 8, 0x1F, 0x40, 0x1F, 0x40, 1, 1, 0x11, 0, 0xFF, 0xD9};
    int w, h;
    CHECK(img_info(hdr, sizeof hdr, &w, &h) == 0 && w == 8000 && h == 8000);
    errno = 0;
    CHECK(img_decode_fit(hdr, sizeof hdr, 10, 10, 0, &im) == -1 && errno == EFBIG);

    // GIF, BMP and the small fixtures are as img_decode.
    unsigned char *g = slurp("img.gif", &n);
    CHECK(img_decode_fit(g, n, 10, 10, 0, &im) == 0 && im.w == 64 && im.h == 48);
    img_rgb_free(&im);
    free(g);
}

// img_decode_fit of a PNG at min_w x min_h against stb at full size, averaged by the
// same N x N blocks (short ones at the right and bottom edges): every channel within
// `tol` (rounding), and the size is the expected one.
static void png_vs_stb(const char *name, int min_w, int min_h, int exp_w, int exp_h, int tol)
{
    size_t n;
    unsigned char *d = slurp_local(name, &n);
    img_rgb fit, full;
    CHECK(img_decode_fit(d, n, min_w, min_h, 0, &fit) == 0);
    CHECK(fit.w == exp_w && fit.h == exp_h);
    CHECK(img_decode(d, n, 0, &full) == 0);
    int f = img__png_factor(full.w, full.h, min_w, min_h);
    int worst = 0;
    for (int oy = 0; oy < fit.h && fit.w == exp_w; oy++)
        for (int ox = 0; ox < fit.w; ox++)
            for (int k = 0; k < 3; k++) {
                long sum = 0, cnt = 0;
                for (int y = oy * f; y < full.h && y < (oy + 1) * f; y++)
                    for (int x = ox * f; x < full.w && x < (ox + 1) * f; x++, cnt++)
                        sum += full.rgb[((size_t)y * full.w + x) * 3 + k];
                int e = abs(fit.rgb[((size_t)oy * fit.w + ox) * 3 + k] - (int)((sum + cnt / 2) / cnt));
                if (e > worst)
                    worst = e;
            }
    if (worst > tol)
        printf("%s %dx%d: worst channel difference %d\n", name, min_w, min_h, worst);
    CHECK(worst <= tol);
    img_rgb_free(&fit);
    img_rgb_free(&full);
    free(d);
}

static void test_png_fit(void)
{
    CHECK(img__png_factor(640, 480, 640, 480) == 1);
    CHECK(img__png_factor(640, 480, 320, 240) == 2);
    CHECK(img__png_factor(640, 480, 321, 240) == 1);
    CHECK(img__png_factor(640, 480, 213, 160) == 3); // ceil(640/3) = 214 >= 213
    CHECK(img__png_factor(640, 480, 1, 1) == 480);
    CHECK(img__png_factor(641, 481, 321, 241) == 2);
    CHECK(img__png_factor(100, 100, 300, 300) == 1); // never enlarged
    png_vs_stb("grad.png", 640, 480, 640, 480, 0);
    png_vs_stb("grad.png", 320, 240, 320, 240, 1);
    png_vs_stb("grad.png", 213, 160, 214, 160, 1); // N = 3: the last column block is short
    png_vs_stb("grad.png", 100, 100, 160, 120, 1); // N = 4: the height (480/100) limits it
    png_vs_stb("grad_odd.png", 321, 241, 321, 241, 1);
    png_vs_stb("gray.png", 32, 24, 32, 24, 1);
    png_vs_stb("pal.png", 32, 24, 32, 24, 1);
    png_vs_stb("interlaced.png", 40, 30, 40, 30, 0);

    size_t n;
    img_rgb im;
    unsigned char *d = slurp_local("interlaced.png", &n); // stb takes it, at full size whatever the minimum
    CHECK(img_decode_fit(d, n, 10, 10, 0, &im) == 0 && im.w == 40 && im.h == 30);
    img_rgb_free(&im);
    free(d);
    d = slurp_local("rgba.png", &n);
    CHECK(img_decode_fit(d, n, 64, 48, 7, &im) == 0 && im.w == 64);
    CHECK(memcmp(im.rgb + (10 * 64 + 40) * 3, img_palette[7], 3) == 0);
    CHECK(memcmp(im.rgb + (10 * 64 + 40) * 3, im.rgb + (47 * 64 + 63) * 3, 3) == 0);
    CHECK(memcmp(im.rgb + (10 * 64 + 5) * 3, img_palette[7], 3) != 0);
    img_rgb_free(&im);
    // Shrunk 2x: a block half in, half out of the alpha edge is not the background; a block out is.
    CHECK(img_decode_fit(d, n, 32, 24, 7, &im) == 0 && im.w == 32 && im.h == 24);
    CHECK(memcmp(im.rgb + (5 * 32 + 25) * 3, img_palette[7], 3) == 0);
    img_rgb_free(&im);
    free(d);

    // A broken PNG: cut in the middle of the data, and a bad bg.
    d = slurp_local("grad.png", &n);
    errno = 0;
    CHECK(img_decode_fit(d, n / 2, 320, 240, 0, &im) == -1 && errno == EINVAL);
    CHECK(im.rgb == NULL);
    free(d);

    // Over the source limit: refused from the header (a crafted IHDR of 8000 x 8000).
    unsigned char hdr[41] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10, 0, 0, 0, 13, 'I', 'H', 'D', 'R',
                             0, 0, 0x1F, 0x40, 0, 0, 0x1F, 0x40, 8, 2, 0, 0, 0, 0, 0, 0, 0,
                             0, 0, 0, 0, 'I', 'D', 'A', 'T'}; // stb reads on to the first IDAT
    int w, h;
    CHECK(img_info(hdr, sizeof hdr, &w, &h) == 0 && w == 8000 && h == 8000);
    errno = 0;
    CHECK(img_decode_fit(hdr, sizeof hdr, 10, 10, 0, &im) == -1 && errno == EFBIG);
}

int main(void)
{
    test_png_fit();
    test_decode_fit();
    test_fixtures();
    test_errors();
    test_alpha();
    test_palette();
    test_dither();
    test_fit();
    test_fvb();
    test_convert();
    if (failed)
        printf("%d check(s) failed\n", failed);
    else
        printf("test_image: all passed\n");
    return failed != 0;
}
