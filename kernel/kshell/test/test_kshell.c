// Host unit tests for kshell's line editor, parsing and hex dump formatting.
// Run with `make test` in kernel/.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "kshell_banner.h"
#include "kshell_format.h"
#include "kshell_line.h"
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

static void test_size_report(void)
{
    unsigned rows = 0, cols = 0;
    const char *report = "\033[8;30;100t";
    assert(kshell_parse_size_report(report, strlen(report), &rows, &cols));
    assert(rows == 30 && cols == 100);
    const char *bad[] = { "\033[8;30t", "\033[8;0;80t", "\033[8;24;80", "\033[A",
                          "\033[8;24;80tx", "\033[9;24;80t", "\033[8;24;99999t" };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++)
        assert(!kshell_parse_size_report(bad[i], strlen(bad[i]), &rows, &cols));
    assert(rows == 30 && cols == 100);   // left alone
}

static void test_datetime_good(void)
{
    struct tm t;
    assert(kshell_parse_datetime("2026-12-06", "14:05", &t) == NULL);
    assert(t.tm_year == 126 && t.tm_mon == 11 && t.tm_mday == 6);
    assert(t.tm_hour == 14 && t.tm_min == 5 && t.tm_sec == 0);
    assert(kshell_parse_datetime("2024-2-29", "0:0:59", &t) == NULL);   // leap day
    assert(t.tm_mon == 1 && t.tm_mday == 29 && t.tm_sec == 59);
}

static void test_datetime_bad(void)
{
    struct tm t;
    const char *bad[][2] = {
        { "2026-12", "10:00" }, { "2026/12/06", "10:00" }, { "1999-01-01", "10:00" },
        { "2100-01-01", "10:00" }, { "2026-13-01", "10:00" }, { "2026-02-29", "10:00" },
        { "2026-04-31", "10:00" }, { "2026-12-06", "24:00" }, { "2026-12-06", "10:60" },
        { "2026-12-06", "10" }, { "2026-12-06", "10:00:" }, { "2026-12-06", "10:00:00x" },
        { "", "" },
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++)
        if (kshell_parse_datetime(bad[i][0], bad[i][1], &t) == NULL) {
            fprintf(stderr, "accepted %s %s\n", bad[i][0], bad[i][1]);
            assert(0);
        }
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


// Line editor: the screen output is collected so tests can check it.
static char screen[4096];
static size_t screen_len;

static void capture(void *ctx, const char *text, size_t len)
{
    (void)ctx;
    assert(screen_len + len < sizeof screen);
    memcpy(screen + screen_len, text, len);
    screen_len += len;
    screen[screen_len] = '\0';
}

static kshell_line_t editor;
static char finished[KSHELL_LINE_MAX + 1];

static void editor_reset(void)
{
    kshell_line_init(&editor, capture, NULL);
    screen_len = 0;
    screen[0] = '\0';
}

// Feed text; returns how many lines it finished (the last is in finished).
static int type(const char *text)
{
    int lines = 0;
    for (; *text != '\0'; text++)
        if (kshell_line_input(&editor, *text, finished))
            lines++;
    return lines;
}

static void clear_screen(void)
{
    screen_len = 0;
    screen[0] = '\0';
}

#define UP   "\x1b[A"
#define DOWN "\x1b[B"

static void test_line_echo_and_enter(void)
{
    editor_reset();
    assert(type("ram 10") == 0);
    CHECK_STR(screen, "ram 10");
    assert(type("\r") == 1);
    CHECK_STR(finished, "ram 10");
    CHECK_STR(screen, "ram 10\n");
}

static void test_line_backspace_and_kill(void)
{
    editor_reset();
    type("ab\x7f" "c");
    CHECK_STR(screen, "ab\b \bc");
    type("\x15");   // Ctrl-U
    assert(type("x\r") == 1);
    CHECK_STR(finished, "x");
}

static void test_line_up_recalls_previous(void)
{
    editor_reset();
    type("ram 10\r");
    type("mmap\r");
    clear_screen();
    type(UP);
    CHECK_STR(screen, "mmap");
    type(UP);
    CHECK_STR(screen, "mmap\b \b\b \b\b \b\b \bram 10");
    assert(type("\r") == 1);
    CHECK_STR(finished, "ram 10");
}

static void test_line_up_at_oldest_rings(void)
{
    editor_reset();
    type(UP);
    CHECK_STR(screen, "\a");   // empty history
    type("help\r");
    type(UP UP);
    assert(type("\r") == 1);
    CHECK_STR(finished, "help");
}

static void test_line_down_returns_to_draft(void)
{
    editor_reset();
    type("help\r");
    type("ra");
    type(UP);
    type(DOWN);
    assert(type("m\r") == 1);
    CHECK_STR(finished, "ram");
    clear_screen();
    type(DOWN);
    CHECK_STR(screen, "\a");   // already on the new line
}

static void test_line_skips_blank_and_repeated(void)
{
    editor_reset();
    type("help\r");
    type("help\r");
    type("  \r");
    type("\r");
    type(UP UP);   // only one entry: the second Up rings
    CHECK_STR(screen + screen_len - 1, "\a");
    assert(type("\r") == 1);
    CHECK_STR(finished, "help");
}

static void test_line_editing_recalled_line_keeps_history(void)
{
    editor_reset();
    type("ram 10\r");
    type(UP "0\r");
    CHECK_STR(finished, "ram 100");
    type(UP UP);
    assert(type("\r") == 1);
    CHECK_STR(finished, "ram 10");
}

static void test_line_history_drops_oldest(void)
{
    editor_reset();
    char cmd[8];
    for (int i = 0; i < KSHELL_HISTORY + 1; i++) {
        snprintf(cmd, sizeof cmd, "c%d\r", i);
        type(cmd);
    }
    for (int i = 0; i < KSHELL_HISTORY; i++)
        type(UP);
    assert(type("\r") == 1);
    CHECK_STR(finished, "c1");   // c0 was dropped
}

static void test_line_other_escapes_are_dropped(void)
{
    editor_reset();
    type("a\x1b[C\x1b[1;5D\x1bOH" "b\r");   // Right, Ctrl-Left, Home
    CHECK_STR(finished, "ab");
}

static void test_line_full_rings(void)
{
    editor_reset();
    for (int i = 0; i < KSHELL_LINE_MAX; i++)
        type("x");
    clear_screen();
    type("y");
    CHECK_STR(screen, "\a");
    assert(type("\r") == 1);
    assert(strlen(finished) == KSHELL_LINE_MAX);
}

static void test_line_utf8_typed_and_erased_whole(void)
{
    editor_reset();
    type("cat caf\xc3\xa9.txt");
    CHECK_STR(screen, "cat caf\xc3\xa9.txt");
    clear_screen();
    type("\x7f\x7f\x7f\x7f\x7f");   // "é.txt"
    CHECK_STR(screen, "\b \b\b \b\b \b\b \b\b \b");
    assert(type("\xe2\x82\xac\r") == 1);
    CHECK_STR(finished, "cat caf\xe2\x82\xac");
}

static void test_line_invalid_utf8_dropped(void)
{
    editor_reset();
    assert(type("a\x80" "b\xc3" "c\xed\xa0\x80" "d\r") == 1);
    CHECK_STR(finished, "abcd");
}

static void test_line_character_that_does_not_fit_rings(void)
{
    editor_reset();
    for (int i = 0; i < KSHELL_LINE_MAX - 1; i++)
        type("x");
    clear_screen();
    type("\xc3\xa9");
    CHECK_STR(screen, "\a");
    assert(type("\r") == 1);
    assert(strlen(finished) == KSHELL_LINE_MAX - 1);
}

static void test_line_ctrl_c_cancels(void)
{
    editor_reset();
    assert(type("ls /s") == 0);
    assert(type("\x03") == 1);
    CHECK_STR(finished, "");
    CHECK_STR(screen, "ls /s^C\n");
    assert(type(UP) == 0);   // the cancelled line is not remembered
    CHECK_STR(screen, "ls /s^C\n\a");
    assert(type("pwd\r") == 1);
    CHECK_STR(finished, "pwd");
}

static void test_banner_places_info_beside_card(void)
{
    const char *info[] = { "Ace of Clubs 0.1", "Chip ESP32-S3" };
    screen_len = 0;
    kshell_banner(info, 2, capture, NULL);
    screen[screen_len] = '\0';

    // One line per card row; info starts at row KSHELL_BANNER_INFO_ROW.
    size_t lines = 0;
    for (size_t i = 0; i < screen_len; i++)
        lines += screen[i] == '\n';
    assert(lines == KSHELL_BANNER_ROWS);
    assert(strncmp(screen, " .----", 6) == 0);
    assert(strstr(screen, "|   Ace of Clubs 0.1\n") != NULL);
    assert(strstr(screen, "|   Chip ESP32-S3\n") != NULL);
    // The first info line is on the third row.
    const char *row = screen;
    for (int r = 0; r < KSHELL_BANNER_INFO_ROW; r++)
        row = strchr(row, '\n') + 1;
    assert(strstr(row, "Ace of Clubs") < strchr(row, '\n'));
}

static void test_banner_drops_extra_info(void)
{
    const char *info[KSHELL_BANNER_INFO_MAX + 1];
    for (size_t i = 0; i < KSHELL_BANNER_INFO_MAX; i++)
        info[i] = "x";
    info[KSHELL_BANNER_INFO_MAX] = "dropped";
    screen_len = 0;
    kshell_banner(info, KSHELL_BANNER_INFO_MAX + 1, capture, NULL);
    screen[screen_len] = '\0';
    assert(strstr(screen, "dropped") == NULL);
}

static void test_banner_cuts_long_info(void)
{
    char longline[300];
    memset(longline, 'y', sizeof longline - 1);
    longline[sizeof longline - 1] = '\0';
    const char *info[] = { longline };
    screen_len = 0;
    kshell_banner(info, 1, capture, NULL);
    screen[screen_len] = '\0';
    size_t lines = 0;
    for (size_t i = 0; i < screen_len; i++)
        lines += screen[i] == '\n';
    assert(lines == KSHELL_BANNER_ROWS);
}

int main(void)
{
    test_line_echo_and_enter();
    test_line_backspace_and_kill();
    test_line_up_recalls_previous();
    test_line_up_at_oldest_rings();
    test_line_down_returns_to_draft();
    test_line_skips_blank_and_repeated();
    test_line_editing_recalled_line_keeps_history();
    test_line_history_drops_oldest();
    test_line_other_escapes_are_dropped();
    test_line_full_rings();
    test_line_utf8_typed_and_erased_whole();
    test_line_invalid_utf8_dropped();
    test_line_character_that_does_not_fit_rings();
    test_line_ctrl_c_cancels();
    test_split_words();
    test_split_empty_line();
    test_split_too_many_words();
    test_hex_with_and_without_prefix();
    test_hex_rejects_bad_text();
    test_range_single_address_shows_default_length();
    test_range_single_address_clips_at_top();
    test_range_start_end_inclusive();
    test_range_errors();
    test_size_report();
    test_datetime_good();
    test_datetime_bad();
    test_hexdump_full_line();
    test_hexdump_short_line_is_padded();
    test_format_size();
    test_banner_places_info_beside_card();
    test_banner_drops_extra_info();
    test_banner_cuts_long_info();
    puts("kshell tests passed");
    return 0;
}
