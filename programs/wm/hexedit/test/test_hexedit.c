// Host test for the hex editor's pure parts (hx_core.c) and file I/O (hx_file.c).
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "hx_core.h"
#include "hx_file.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static void test_parse_find(void)
{
    uint8_t b[8];
    size_t n = 0;
    CHECK(hx_parse_find("7F 45 4C", b, sizeof b, &n) == 0 && n == 3 && b[0] == 0x7F && b[2] == 0x4C);
    CHECK(hx_parse_find("7f454c", b, sizeof b, &n) == 0 && n == 3 && b[1] == 0x45);
    CHECK(hx_parse_find("\"ELF\"", b, sizeof b, &n) == 0 && n == 3 && memcmp(b, "ELF", 3) == 0);
    CHECK(hx_parse_find("\"\"", b, sizeof b, &n) == -1);
    CHECK(hx_parse_find("\"ab", b, sizeof b, &n) == -1);
    CHECK(hx_parse_find("7F4", b, sizeof b, &n) == -1);
    CHECK(hx_parse_find("7G", b, sizeof b, &n) == -1);
    CHECK(hx_parse_find("", b, sizeof b, &n) == -1);
    CHECK(hx_parse_find("   ", b, sizeof b, &n) == -1);
    CHECK(hx_parse_find("01 02 03 04 05 06 07 08 09", b, sizeof b, &n) == -1);
    CHECK(hx_parse_find("01 02 03 04 05 06 07 08", b, sizeof b, &n) == 0 && n == 8);
    CHECK(hx_parse_find("  7F  ", b, sizeof b, &n) == 0 && n == 1 && b[0] == 0x7F);
    CHECK(hx_parse_find("7 F", b, sizeof b, &n) == -1);
}

static void test_parse_offset(void)
{
    size_t o = 0;
    CHECK(hx_parse_offset("1F0", &o) == 0 && o == 0x1F0);
    CHECK(hx_parse_offset("0x1f0", &o) == 0 && o == 0x1F0);
    CHECK(hx_parse_offset(" 10 ", &o) == 0 && o == 0x10);
    CHECK(hx_parse_offset("-1", &o) == -1);
    CHECK(hx_parse_offset("xyz", &o) == -1);
    CHECK(hx_parse_offset("0x", &o) == -1);
    CHECK(hx_parse_offset("", &o) == -1);
    CHECK(hx_parse_offset("FFFFFFFFFFFFFFFFFF", &o) == -1);
    CHECK(hx_parse_offset("1 2", &o) == -1);
}

static void test_find(void)
{
    const uint8_t h[] = { 1, 2, 3, 4, 2, 3, 9 };
    const uint8_t p[] = { 2, 3 };
    CHECK(hx_find(h, 7, p, 2, 0) == 1);
    CHECK(hx_find(h, 7, p, 2, 2) == 4);
    CHECK(hx_find(h, 7, p, 2, 5) == 1);       // wraps
    const uint8_t one[] = { 1, 2, 3, 9, 9 };
    CHECK(hx_find(one, 5, p, 2, 3) == 1);
    const uint8_t q[] = { 7 };
    CHECK(hx_find(h, 7, q, 1, 0) == -1);
    const uint8_t big[] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    CHECK(hx_find(h, 7, big, 8, 0) == -1);
    const uint8_t e[] = { 3, 9 };
    CHECK(hx_find(h, 7, e, 2, 0) == 5);       // ends at the last byte
    CHECK(hx_find(h, 7, p, 2, 7) == 1);       // from == n
    CHECK(hx_find(h, 7, p, 0, 0) == -1);
}

static void test_status(void)
{
    char s[96];
    uint8_t d[4096];
    memset(d, 0, sizeof d);
    d[496] = 0x7F;
    hx_status(s, sizeof s, d, 4096, 496, 12, false);
    CHECK(strcmp(s, "Offset 0x1F0 (496) | 0x7F 127 | Sel 12 | OVR | 4096 bytes") == 0);
    hx_status(s, sizeof s, d, 4096, 4096, 0, true);
    CHECK(strcmp(s, "Offset 0x1000 (4096) | INS | 4096 bytes") == 0);
    hx_status(s, sizeof s, d, 0, 0, 0, false);
    CHECK(strcmp(s, "Offset 0x0 (0) | OVR | 0 bytes") == 0);
}

static void test_title(void)
{
    char t[64];
    hx_title(t, sizeof t, "", false);
    CHECK(strcmp(t, "Untitled - Hex Editor") == 0);
    hx_title(t, sizeof t, "/sd/a/hx.bin", true);
    CHECK(strcmp(t, "*hx.bin - Hex Editor") == 0);
    hx_title(t, sizeof t, "x.bin", false);
    CHECK(strcmp(t, "x.bin - Hex Editor") == 0);
}

static void test_file(void)
{
    char path[] = "/tmp/hxtestXXXXXX";
    int fd = mkstemp(path);
    CHECK(fd >= 0);
    close(fd);
    const uint8_t d[] = { 0, 1, 0xFF, 0, 0x7F };
    char err[100] = "";
    CHECK(hx_save(path, d, sizeof d, err, sizeof err) == 0);
    uint8_t *got = NULL;
    size_t n = 0;
    CHECK(hx_load(path, &got, &n, err, sizeof err) == 0 && n == 5 && memcmp(got, d, 5) == 0);
    free(got);
    CHECK(hx_save(path, d, 0, err, sizeof err) == 0);
    CHECK(hx_load(path, &got, &n, err, sizeof err) == 0 && n == 0);
    free(got);
    unlink(path);
    CHECK(hx_load(path, &got, &n, err, sizeof err) == -1 && errno == ENOENT);
    CHECK(hx_save("/nonexistent-dir/x", d, 1, err, sizeof err) == -1 && err[0] != '\0');
    // too big
    fd = open(path, O_WRONLY | O_CREAT, 0600);        // O_WRONLY|O_CREAT
    CHECK(fd >= 0 && ftruncate(fd, HX_MAX + 1) == 0);
    close(fd);
    CHECK(hx_load(path, &got, &n, err, sizeof err) == -1 && errno == EFBIG && strstr(err, "1025 KB") != NULL);
    unlink(path);
}

int main(void)
{
    test_parse_find();
    test_parse_offset();
    test_find();
    test_status();
    test_title();
    test_file();
    printf("test_hexedit: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
