// Host unit tests for kshell's parsing and hex dump formatting.
// Run with `make test` in src/.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "kshell_format.h"
#include "kshell_parse.h"

#define CHECK_STR(actual, expected) do {                                     \
        const char *a_ = (actual), *e_ = (expected);                         \
        if (strcmp(a_, e_) != 0) {                                           \
            fprintf(stderr, "%s:%d: got \"%s\", expected \"%s\"\n",          \
                    __FILE__, __LINE__, a_, e_);                             \
            assert(0);                                                       \
        }                                                                    \
    } while (0)

static void test_split_words(void)
{
    char line[] = "  wram\t42 13  0xAA\n";
    char *argv[8];
    assert(kshell_split(line, argv, 8) == 4);
    CHECK_STR(argv[0], "wram");
    CHECK_STR(argv[1], "42");
    CHECK_STR(argv[2], "13");
    CHECK_STR(argv[3], "0xAA");
}

static void test_split_empty_line(void)
{
    char line[] = " \t\n";
    char *argv[4];
    assert(kshell_split(line, argv, 4) == 0);
}

static void test_split_too_many_words(void)
{
    char line[] = "a b c";
    char *argv[2];
    assert(kshell_split(line, argv, 2) == -1);
}

static void test_hex_with_and_without_prefix(void)
{
    uint32_t v;
    assert(kshell_parse_hex("42", &v) && v == 0x42);
    assert(kshell_parse_hex("0x42", &v) && v == 0x42);
    assert(kshell_parse_hex("0XfF", &v) && v == 0xFF);
    assert(kshell_parse_hex("3FC88000", &v) && v == 0x3FC88000);
    assert(kshell_parse_hex("FFFFFFFF", &v) && v == 0xFFFFFFFF);
    assert(kshell_parse_hex("000000042", &v) && v == 0x42);
}

static void test_hex_rejects_bad_text(void)
{
    uint32_t v = 7;
    assert(!kshell_parse_hex("", &v));
    assert(!kshell_parse_hex("0x", &v));
    assert(!kshell_parse_hex("12G", &v));
    assert(!kshell_parse_hex("-1", &v));
    assert(!kshell_parse_hex("100000000", &v));   // 33 bits
    assert(v == 7);                               // untouched on failure
}

static void test_range_single_address_shows_default_length(void)
{
    uint32_t s, e;
    assert(kshell_parse_range("0", &s, &e) == NULL);
    assert(s == 0 && e == KSHELL_DEFAULT_DUMP_LEN - 1);
    assert(kshell_parse_range("3FC88000", &s, &e) == NULL);
    assert(s == 0x3FC88000 && e == 0x3FC88000 + 255);
}

static void test_range_single_address_clips_at_top(void)
{
    uint32_t s, e;
    assert(kshell_parse_range("FFFFFF00", &s, &e) == NULL);
    assert(s == 0xFFFFFF00 && e == 0xFFFFFFFF);
}

static void test_range_start_end_inclusive(void)
{
    uint32_t s, e;
    assert(kshell_parse_range("0..FF", &s, &e) == NULL);
    assert(s == 0 && e == 0xFF);
    assert(kshell_parse_range("0x10..0x10", &s, &e) == NULL);
    assert(s == 0x10 && e == 0x10);
}

static void test_range_errors(void)
{
    uint32_t s, e;
    assert(kshell_parse_range("xyz", &s, &e) != NULL);
    assert(kshell_parse_range("..FF", &s, &e) != NULL);
    assert(kshell_parse_range("10..", &s, &e) != NULL);
    assert(kshell_parse_range("10..2..3", &s, &e) != NULL);
    assert(kshell_parse_range("FF..10", &s, &e) != NULL);
}

static void test_hexdump_full_line(void)
{
    char out[KSHELL_HEXDUMP_LINE];
    const uint8_t bytes[16] = "Hello\0\x01\x7F" "ABCDEFGH";
    size_t n = kshell_hexdump_line(out, 0x3FC88000, bytes, 16);
    CHECK_STR(out, "3FC88000  48 65 6C 6C 6F 00 01 7F  41 42 43 44 45 46 47 48  |Hello...ABCDEFGH|");
    assert(n == strlen(out));
    assert(n < KSHELL_HEXDUMP_LINE);
}

static void test_hexdump_short_line_is_padded(void)
{
    char out[KSHELL_HEXDUMP_LINE];
    const uint8_t bytes[] = { 'h', 'i', 0xFF };
    kshell_hexdump_line(out, 0x42, bytes, 3);
    // 13 missing bytes at 3 columns each, plus the middle gap, then " |".
    CHECK_STR(out, "00000042  68 69 FF "
                   "                                       "   // 13 x 3
                   " "                                         // middle gap
                   " |hi.|");
}

static void test_format_size(void)
{
    char out[KSHELL_SIZE_TEXT];
    kshell_format_size(out, 0x2000000);  CHECK_STR(out, "32M");
    kshell_format_size(out, 480 * 1024); CHECK_STR(out, "480K");
    kshell_format_size(out, 1536);       CHECK_STR(out, "1536");   // 1.5K: not a whole K
    kshell_format_size(out, 100);        CHECK_STR(out, "100");
    kshell_format_size(out, 0);          CHECK_STR(out, "0");
    kshell_format_size(out, 1ull << 32); CHECK_STR(out, "4096M");
}

int main(void)
{
    test_split_words();
    test_split_empty_line();
    test_split_too_many_words();
    test_hex_with_and_without_prefix();
    test_hex_rejects_bad_text();
    test_range_single_address_shows_default_length();
    test_range_single_address_clips_at_top();
    test_range_start_end_inclusive();
    test_range_errors();
    test_hexdump_full_line();
    test_hexdump_short_line_is_padded();
    test_format_size();
    puts("kshell tests passed");
    return 0;
}
