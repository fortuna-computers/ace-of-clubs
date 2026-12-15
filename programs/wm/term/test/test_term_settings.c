#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "term_settings.h"

int main(void)
{
    for (int i = 0; i < TS_SCHEMES; i++)
        assert(ts_scheme_find(ts_schemes[i].fg, ts_schemes[i].bg, ts_schemes[i].cursor) == i);
    assert(ts_scheme_find(15, 0, 7) == TS_CUSTOM);   // the cursor counts
    assert(ts_scheme_find(1, 2, 3) == TS_CUSTOM);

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

    assert(ts_parse_inset("0", &n) == 0 && n == 0);
    assert(ts_parse_inset("20", &n) == 0 && n == 20);
    n = 7;
    assert(ts_parse_inset("21", &n) == -1 && n == 7);
    assert(ts_parse_inset("", &n) == -1 && ts_parse_inset("-1", &n) == -1);
    assert(ts_parse_inset("2x", &n) == -1 && ts_parse_inset(NULL, &n) == -1);

    char buf[12];
    ts_format_int(100000, buf, sizeof buf);
    assert(strcmp(buf, "100000") == 0);
    assert(strcmp(ts_shape_names[2], "bar") == 0 && ts_shape_names[3] == NULL);
    puts("test_term_settings: ok");
    return 0;
}
