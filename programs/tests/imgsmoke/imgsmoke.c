// imgsmoke FILE...: decode images with stb_image (sdk/stb/) and time it (task
// 17.6a). Per file: size, channels, decode time, and the PSRAM the decoded
// pixels keep. imgsmoke -c W H FILE...: run img_convert (sdk/image/, 17.6b) to
// fit W x H and print the result's size, FVB bytes and time. The smoke run is
// not in the battery (run it by hand after compiler or clock changes, see
// README); `-c` is checked by test/board/images.t.
#include "image.h"
#include "stb_image.h"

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
    int first = 1, max_w = 0, max_h = 0;
    if (argc >= 2 && strcmp(argv[1], "-c") == 0) {
        first = argc < 5 ? argc : 4; // too few arguments: the usage message below
        if (argc >= 5 && ((max_w = atoi(argv[2])) < 1 || (max_h = atoi(argv[3])) < 1)) {
            fprintf(stderr, "imgsmoke: -c needs a width and a height of at least 1\n");
            return 2;
        }
    }
    if (argc <= first) {
        fprintf(stderr, "usage: imgsmoke file...\n       imgsmoke -c W H file...\n");
        return 2;
    }
    int failed = 0;
    for (int i = first; i < argc; i++)
        failed += max_w ? convert(argv[i], max_w, max_h) : smoke(argv[i]);
    return failed ? 1 : 0;
}
