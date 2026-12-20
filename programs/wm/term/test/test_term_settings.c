#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "term_settings.h"

int main(void)
{
    int n = -5;
    assert(ts_parse_scrollback("0", &n) == 0 && n == 0);
    assert(ts_parse_scrollback("1000", &n) == 0 && n == 1000);
    assert(ts_parse_scrollback("100000", &n) == 0 && n == 100000);
    n = 7;
    assert(ts_parse_scrollback("100001", &n) == -1 && n == 7);
    assert(ts_parse_scrollback("", &n) == -1);
    assert(ts_parse_scrollback("-1", &n) == -1);
    assert(ts_parse_scrollback("12a", &n) == -1);
    assert(ts_parse_scrollback(" 5", &n) == -1);
    assert(ts_parse_scrollback("99999999999999999999", &n) == -1);
    assert(ts_parse_scrollback(NULL, &n) == -1);

    char buf[12];
    ts_format_int(100000, buf, sizeof buf);
    assert(strcmp(buf, "100000") == 0);
    assert(strcmp(ts_shape_names[2], "bar") == 0 && ts_shape_names[3] == NULL);
    char key[32];
    ts_theme_key(NULL, key, sizeof key);
    assert(strcmp(key, "term") == 0);
    ts_theme_key("/sys/sh/cpm", key, sizeof key);
    assert(strcmp(key, "cpm") == 0);
    ts_theme_key("cpm", key, sizeof key);
    assert(strcmp(key, "cpm") == 0);
    ts_theme_key("/sd/My Game.COM", key, sizeof key);
    assert(strcmp(key, "my_game_com") == 0);
    ts_theme_key("/sys/", key, sizeof key);
    assert(strcmp(key, "term") == 0);
    ts_theme_key("/a/0123456789012345678901234567890123456789", key, sizeof key);
    assert(strlen(key) == 31);
    puts("test_term_settings: ok");
    return 0;
}
