// Host test of our build of zlib (sdk/zlib/, upstream unchanged): checks that it
// compiles and works here, not zlib itself.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <zlib.h>

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failed++; } } while (0)

static void make_data(unsigned char *p, size_t n)
{
    unsigned x = 12345;
    for (size_t i = 0; i < n; i++) {
        x = x * 1103515245u + 12345u;
        p[i] = (i / 256) % 2 ? (unsigned char)(x >> 16) : (unsigned char)('a' + i % 7);   // noise and text
    }
}

int main(void)
{
    CHECK(crc32(0, (const Bytef *)"123456789", 9) == 0xCBF43926u);

    size_t n = 100 * 1024;
    unsigned char *data = malloc(n), *back = malloc(n);
    uLongf clen = compressBound(n), blen = n;
    unsigned char *comp = malloc(clen);
    make_data(data, n);
    CHECK(compress2(comp, &clen, data, n, 6) == Z_OK);
    CHECK(uncompress(back, &blen, comp, clen) == Z_OK);
    CHECK(blen == n && !memcmp(data, back, n));

    char path[] = "/tmp/test_zlib_XXXXXX";
    int fd = mkstemp(path);
    CHECK(fd >= 0);
    gzFile gz = gzdopen(fd, "wb9");
    CHECK(gz && gzwrite(gz, data, n) == (int)n);
    CHECK(gzclose(gz) == Z_OK);
    gz = gzopen(path, "rb");
    memset(back, 0, n);
    CHECK(gz && gzread(gz, back, n) == (int)n && !memcmp(data, back, n));
    CHECK(gzdirect(gz) == 0);
    CHECK(gzclose(gz) == Z_OK);
    unlink(path);

    printf("test_zlib: %s\n", failed ? "FAILED" : "all passed");
    return failed != 0;
}
