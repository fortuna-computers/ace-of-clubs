// Host unit tests for the UTF-8 helpers. Run with `make test` in kernel/.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "utf8.h"

// Feed every byte of input; return the finished characters, concatenated.
static const char *decode(const char *input)
{
    static char out[64];
    size_t used = 0;
    utf8_decoder_t d;
    utf8_reset(&d);
    for (const char *p = input; *p != '\0'; p++) {
        size_t n = utf8_feed(&d, *p);
        memcpy(out + used, d.buf, n);
        used += n;
    }
    out[used] = '\0';
    return out;
}

static void check(const char *input, const char *expected, int line)
{
    const char *got = decode(input);
    if (strcmp(got, expected) != 0) {
        fprintf(stderr, "%s:%d: decoded %zu bytes, expected %zu\n",
                __FILE__, line, strlen(got), strlen(expected));
        assert(0);
    }
}
#define CHECK(input, expected) check(input, expected, __LINE__)

static void test_ascii_passes(void)
{
    CHECK("ls -l", "ls -l");
}

static void test_valid_characters_of_each_length(void)
{
    CHECK("\xc3\xa9", "\xc3\xa9");                  // é
    CHECK("\xe2\x82\xac", "\xe2\x82\xac");          // €
    CHECK("\xf0\x9f\x82\xa1", "\xf0\x9f\x82\xa1");  // 🂡 ace of spades
    CHECK("a\xc3\xa9z", "a\xc3\xa9z");
}

static void test_one_byte_at_a_time(void)
{
    utf8_decoder_t d;
    utf8_reset(&d);
    assert(utf8_feed(&d, '\xe2') == 0);
    assert(utf8_feed(&d, '\x82') == 0);
    assert(utf8_feed(&d, '\xac') == 3);
    assert(memcmp(d.buf, "\xe2\x82\xac", 3) == 0);
    assert(utf8_feed(&d, 'x') == 1 && d.buf[0] == 'x');
}

static void test_stray_and_invalid_bytes_dropped(void)
{
    CHECK("a\x80z", "az");          // lone continuation byte
    CHECK("a\xc0\xafz", "az");      // C0, C1: overlong only
    CHECK("a\xf5\x80z", "az");      // above U+10FFFF
    CHECK("a\xffz", "az");
}

static void test_cut_short_restarts_with_the_next_byte(void)
{
    CHECK("\xc3" "a", "a");
    CHECK("\xe2\x82\xc3\xa9", "\xc3\xa9");
}

static void test_overlong_surrogate_and_too_large_dropped(void)
{
    CHECK("\xe0\x80\xaf", "");       // overlong '/'
    CHECK("\xf0\x80\x80\xaf", "");   // overlong '/'
    CHECK("\xed\xa0\x80", "");       // U+D800 surrogate
    CHECK("\xf4\x90\x80\x80", "");   // U+110000
    CHECK("\xed\x9f\xbf", "\xed\x9f\xbf");          // U+D7FF is fine
    CHECK("\xf4\x8f\xbf\xbf", "\xf4\x8f\xbf\xbf");  // U+10FFFF is fine
}

static void test_last_start(void)
{
    assert(utf8_last_start("", 0) == 0);
    assert(utf8_last_start("ab", 2) == 1);
    assert(utf8_last_start("a\xc3\xa9", 3) == 1);
    assert(utf8_last_start("\xf0\x9f\x82\xa1", 4) == 0);
    assert(utf8_last_start("x\xe2\x82\xac", 4) == 1);
}

int main(void)
{
    test_ascii_passes();
    test_valid_characters_of_each_length();
    test_one_byte_at_a_time();
    test_stray_and_invalid_bytes_dropped();
    test_cut_short_restarts_with_the_next_byte();
    test_overlong_surrogate_and_too_large_dropped();
    test_last_start();
    printf("utf8: all tests passed\n");
    return 0;
}
