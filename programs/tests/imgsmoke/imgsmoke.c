// imgsmoke FILE...: decode images with stb_image (sdk/stb/) and time it (task
// 17.6a). Per file: size, channels, decode time, and the PSRAM the decoded
// pixels keep. Not in the battery: run it by hand after compiler or clock
// changes (see README).
#include "stb_image.h"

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

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: imgsmoke file...\n");
        return 2;
    }
    int failed = 0;
    for (int i = 1; i < argc; i++)
        failed += smoke(argv[i]);
    return failed ? 1 : 0;
}
