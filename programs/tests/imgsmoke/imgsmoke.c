// imgsmoke FILE...: decode images with stb_image (sdk/stb/) and time it (task
// 17.6a). Per file: size, channels, decode time, and the PSRAM the decoded
// pixels keep. imgsmoke -c W H FILE...: run img_convert (sdk/image/, 17.6b) to
// fit W x H and print the result's size, FVB bytes and time. The smoke run is
// not in the battery (run it by hand after compiler or clock changes, see
// README); `-c` is checked by test/board/images.t.
#include "image.h"
#include "stb_image.h"
#include "jpegdec.h"
#include "spng.h"

#include <errno.h>
#include <string.h>

#include <ace/mem.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static long long now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}

static size_t psram_free(void)
{
    ace_mem_info_t mi;
    return ace_mem_info(&mi) == 0 ? mi.psram.free : 0;
}

// Read the whole file into a malloc'd buffer; NULL (and a message) on failure.
static unsigned char *read_file(const char *path, long *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        perror(path);
        return NULL;
    }
    unsigned char *buf = NULL;
    long n = -1;
    if (fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) > 0 && fseek(f, 0, SEEK_SET) == 0)
        buf = malloc(n);
    if (buf && fread(buf, 1, n, f) != (size_t)n) {
        free(buf);
        buf = NULL;
    }
    if (!buf)
        fprintf(stderr, "imgsmoke: %s: cannot read the file\n", path);
    fclose(f);
    *size = n;
    return buf;
}

// Returns 0 if the file decoded.
static int smoke(const char *path)
{
    long size;
    unsigned char *buf = read_file(path, &size);
    if (!buf)
        return 1;
    int w, h, c;
    if (!stbi_info_from_memory(buf, size, &w, &h, &c)) {
        printf("%s: error: %s\n", path, stbi_failure_reason());
        free(buf);
        return 1;
    }
    size_t before = psram_free();
    long long t0 = now_us();
    unsigned char *px = stbi_load_from_memory(buf, size, &w, &h, &c, 3);
    long long us = now_us() - t0;
    size_t after = psram_free();
    if (!px) {
        printf("%s: error: %s\n", path, stbi_failure_reason());
        free(buf);
        return 1;
    }
    printf("%s: %d x %d, %d channels, decode %lld ms, kept %ld KB (pixels %d KB), first pixel %d %d %d\n",
           path, w, h, c, us / 1000, (long)(before - after) / 1024, w * h * 3 / 1024, px[0], px[1],
           px[2]);
    stbi_image_free(px);
    free(buf);
    return 0;
}

// -m: the decode img_decode does (4 channels, no size limit), printing the PSRAM
// the decoder needed at its peak. min_free is a low-water mark since boot, so
// the peak is only valid when it dropped below the free size before the decode.
static int measure(const char *path, int argc3)
{
    long size;
    unsigned char *buf = read_file(path, &size);
    if (!buf)
        return 1;
    int w, h, c;
    ace_mem_info_t mi;
    ace_mem_info(&mi);
    size_t before = mi.psram.free, low_before = mi.psram.min_free;
    int want = argc3 ? 3 : 4;
    unsigned char *px = stbi_load_from_memory(buf, size, &w, &h, &c, want);
    if (!px) {
        printf("%s: error: %s\n", path, stbi_failure_reason());
        free(buf);
        return 1;
    }
    ace_mem_info(&mi);
    size_t kept = before - mi.psram.free;
    if (mi.psram.min_free < low_before && mi.psram.min_free < before) {
        size_t peak = before - mi.psram.min_free;
        printf("%s: %d x %d, peak %ld KB = %.2f B/px, kept %ld KB (file %ld KB)\n", path, w, h,
               (long)peak / 1024, (double)peak / ((double)w * h), (long)kept / 1024, size / 1024);
    } else {
        printf("%s: %d x %d, peak unknown (low-water mark not passed), kept %ld KB\n", path, w, h,
               (long)kept / 1024);
    }
    stbi_image_free(px);
    free(buf);
    return 0;
}

// The PSRAM peak of a decode (see measure): begin() before, end() after.
typedef struct {
    size_t before, low_before;
} peak_t;

static void peak_begin(peak_t *pk)
{
    ace_mem_info_t mi;
    ace_mem_info(&mi);
    pk->before = mi.psram.free;
    pk->low_before = mi.psram.min_free;
}

// The peak in KB, or -1 if the low-water mark did not pass the earlier one.
static long peak_end(const peak_t *pk)
{
    ace_mem_info_t mi;
    ace_mem_info(&mi);
    if (mi.psram.min_free < pk->low_before && mi.psram.min_free < pk->before)
        return (long)(pk->before - mi.psram.min_free) / 1024;
    return -1;
}

typedef struct {
    unsigned char *rgb; // out_w * out_h * 3
    int out_w, out_h, bad;
} jdec_t;

// JPEGDEC hands blocks of RGB565 pixels at (x, y) of the scaled picture.
static int jpeg_draw(JPEGDRAW *d)
{
    jdec_t *j = d->pUser;
    for (int yy = 0; yy < d->iHeight; yy++) {
        int y = d->y + yy;
        if (y >= j->out_h)
            break;
        for (int xx = 0; xx < d->iWidthUsed; xx++) {
            int x = d->x + xx;
            if (x >= j->out_w)
                break;
            unsigned p = d->pPixels[yy * d->iWidth + xx];
            unsigned char *o = j->rgb + ((size_t)y * j->out_w + x) * 3;
            o[0] = ((p >> 11) & 31) * 255 / 31;
            o[1] = ((p >> 5) & 63) * 255 / 63;
            o[2] = (p & 31) * 255 / 31;
        }
    }
    return 1;
}

// -j SCALE: JPEGDEC decode at 1, 2, 4 or 8 into an RGB buffer.
static int jdecode(const char *path, int scale)
{
    long size;
    unsigned char *buf = read_file(path, &size);
    if (!buf)
        return 1;
    int opt = scale == 2 ? JPEG_SCALE_HALF : scale == 4 ? JPEG_SCALE_QUARTER : scale == 8 ? JPEG_SCALE_EIGHTH : 0;
    JPEGIMAGE *jp = malloc(sizeof(JPEGIMAGE));
    if (!jp) {
        free(buf);
        return 1;
    }
    peak_t pk;
    peak_begin(&pk);
    long long t0 = now_us();
    if (!JPEG_openRAM(jp, buf, size, jpeg_draw)) {
        printf("%s: open error %d\n", path, JPEG_getLastError(jp));
        free(jp);
        free(buf);
        return 1;
    }
    int w = JPEG_getWidth(jp), h = JPEG_getHeight(jp);
    jdec_t j = {0};
    j.out_w = (w + scale - 1) / scale;
    j.out_h = (h + scale - 1) / scale;
    j.rgb = calloc((size_t)j.out_w * j.out_h, 3);
    if (!j.rgb) {
        printf("%s: no memory for %d x %d\n", path, j.out_w, j.out_h);
        JPEG_close(jp);
        free(jp);
        free(buf);
        return 1;
    }
    JPEG_setPixelType(jp, RGB565_LITTLE_ENDIAN);
    jp->pUser = &j;
    int ok = JPEG_decode(jp, 0, 0, opt);
    long long us = now_us() - t0;
    long peak = peak_end(&pk);
    // Mean of each quadrant (top-left, top-right, bottom-left, bottom-right), to see
    // whether the picture fills the frame (a DC-only decode at the wrong scale does not).
    long long qs[4] = {0}, qn[4] = {0};
    for (int y = 0; y < j.out_h; y += 3)
        for (int x = 0; x < j.out_w; x += 3) {
            int q = (y >= j.out_h / 2) * 2 + (x >= j.out_w / 2);
            qs[q] += j.rgb[((size_t)y * j.out_w + x) * 3 + 1];
            qn[q]++;
        }
    printf("%s: %d x %d type %d bpp %d sub %x, 1/%d -> %d x %d, %s (err %d), %lld ms, peak %ld KB, rgb %d KB, green mean by quadrant %d %d %d %d\n",
           path, w, h, jp->ucMode, JPEG_getBpp(jp), JPEG_getSubSample(jp), scale, j.out_w, j.out_h,
           ok ? "ok" : "FAILED", JPEG_getLastError(jp), us / 1000, peak, j.out_w * j.out_h * 3 / 1024,
           (int)(qs[0] / (qn[0] ? qn[0] : 1)), (int)(qs[1] / (qn[1] ? qn[1] : 1)), (int)(qs[2] / (qn[2] ? qn[2] : 1)),
           (int)(qs[3] / (qn[3] ? qn[3] : 1)));
    free(j.rgb);
    JPEG_close(jp);
    free(jp);
    free(buf);
    return ok ? 0 : 1;
}

// -p N: libspng row by row, N rows and N columns averaged into one pixel.
static int pdecode(const char *path, int n)
{
    long size;
    unsigned char *buf = read_file(path, &size);
    if (!buf)
        return 1;
    peak_t pk;
    peak_begin(&pk);
    long long t0 = now_us();
    spng_ctx *ctx = spng_ctx_new(0);
    struct spng_ihdr ih;
    int r = ctx ? spng_set_image_limits(ctx, 50000, 50000) : -1;
    if (r == 0)
        r = spng_set_png_buffer(ctx, buf, size);
    if (r == 0)
        r = spng_get_ihdr(ctx, &ih);
    size_t rowlen = 0;
    if (r == 0)
        r = spng_decoded_image_size(ctx, SPNG_FMT_RGB8, &rowlen);
    if (r == 0)
        rowlen /= (size_t)ih.height;
    if (r == 0)
        r = spng_decode_image(ctx, NULL, 0, SPNG_FMT_RGB8, SPNG_DECODE_PROGRESSIVE);
    if (r) {
        printf("%s: error %d: %s\n", path, r, spng_strerror(r));
        spng_ctx_free(ctx);
        free(buf);
        return 1;
    }
    int ow = (int)ih.width / n, oh = (int)ih.height / n;
    unsigned char *row = malloc(rowlen), *out = malloc((size_t)ow * oh * 3);
    unsigned *acc = calloc((size_t)ow * 3, sizeof(unsigned));
    int rows = 0, passes_seen = 0, last_pass = -1;
    char order[200] = "";
    if (row && out && acc)
        for (;;) {
            struct spng_row_info ri;
            spng_get_row_info(ctx, &ri);
            r = spng_decode_row(ctx, row, rowlen);
            if (r && r != SPNG_EOI)
                break;
            if (ih.interlace_method) {
                if ((int)ri.pass != last_pass) {
                    size_t l = strlen(order);
                    snprintf(order + l, sizeof order - l, " pass%d@row%d", (int)ri.pass, (int)ri.scanline_idx);
                    last_pass = ri.pass;
                    passes_seen++;
                }
            } else {
                int y = ri.row_num;
                if (y / n < oh) {
                    for (int x = 0; x < ow * n; x++)
                        for (int c = 0; c < 3; c++)
                            acc[(x / n) * 3 + c] += row[x * 3 + c];
                    if (y % n == n - 1) {
                        for (int i = 0; i < ow * 3; i++)
                            out[(size_t)(y / n) * ow * 3 + i] = acc[i] / (n * n);
                        memset(acc, 0, (size_t)ow * 3 * sizeof(unsigned));
                    }
                }
            }
            rows++;
            if (r == SPNG_EOI)
                break;
        }
    long long us = now_us() - t0;
    long peak = peak_end(&pk);
    printf("%s: %lu x %lu depth %d color %d interlace %d, %d rows read, 1/%d -> %d x %d, %s, %lld ms, peak %ld KB, rowlen %zu%s%s\n",
           path, (unsigned long)ih.width, (unsigned long)ih.height, ih.bit_depth, ih.color_type, ih.interlace_method, rows, n, ow, oh,
           r == SPNG_EOI ? "ok" : spng_strerror(r), us / 1000, peak, rowlen, order[0] ? ", passes:" : "", order);
    free(row);
    free(out);
    free(acc);
    spng_ctx_free(ctx);
    free(buf);
    return r == SPNG_EOI ? 0 : 1;
}

// Returns 0 if the file converted.
static int convert(const char *path, int max_w, int max_h)
{
    long size;
    unsigned char *buf = read_file(path, &size);
    if (!buf)
        return 1;
    void *fvb;
    size_t fvb_n;
    int w, h;
    long long t0 = now_us();
    int r = img_convert(buf, size, max_w, max_h, 0, IMG_DITHER_FS, &fvb, &fvb_n, &w, &h);
    long long us = now_us() - t0;
    free(buf);
    if (r < 0) {
        printf("%s: error: %s\n", path, strerror(errno));
        return 1;
    }
    printf("%s: -> %d x %d, FVB %zu bytes (%s), %lld ms\n", path, w, h, fvb_n,
           ((unsigned char *)fvb)[8] ? "rle" : "raw", us / 1000);
    free(fvb);
    return 0;
}

int main(int argc, char **argv)
{
    int first = 1, max_w = 0, max_h = 0, mode_m = 0, ch3 = 0, mode_j = 0, mode_p = 0, arg = 1;
    if (argc >= 2 && (strcmp(argv[1], "-m") == 0 || strcmp(argv[1], "-m3") == 0)) {
        mode_m = 1;
        ch3 = argv[1][2] == '3';
        first = 2;
    } else if (argc >= 3 && (strcmp(argv[1], "-j") == 0 || strcmp(argv[1], "-p") == 0)) {
        mode_j = argv[1][1] == 'j';
        mode_p = !mode_j;
        arg = atoi(argv[2]);
        first = 3;
        if (arg < 1) {
            fprintf(stderr, "imgsmoke: %s needs a number of at least 1\n", argv[1]);
            return 2;
        }
    } else if (argc >= 2 && strcmp(argv[1], "-c") == 0) {
        first = argc < 5 ? argc : 4; // too few arguments: the usage message below
        if (argc >= 5 && ((max_w = atoi(argv[2])) < 1 || (max_h = atoi(argv[3])) < 1)) {
            fprintf(stderr, "imgsmoke: -c needs a width and a height of at least 1\n");
            return 2;
        }
    }
    if (argc <= first) {
        fprintf(stderr, "usage: imgsmoke file...\n       imgsmoke -c W H file...\n       imgsmoke -m file...\n       imgsmoke -j SCALE file...\n       imgsmoke -p N file...\n");
        return 2;
    }
    int failed = 0;
    for (int i = first; i < argc; i++)
        failed += mode_j ? jdecode(argv[i], arg) : mode_p ? pdecode(argv[i], arg) : mode_m ? measure(argv[i], ch3) : max_w ? convert(argv[i], max_w, max_h) : smoke(argv[i]);
    return failed ? 1 : 0;
}
