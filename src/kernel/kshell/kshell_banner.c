// kshell's boot banner: card drawing and layout. See kshell_banner.h.
#include "kshell_banner.h"

#include <stdio.h>
#include <string.h>

static const char *const card[KSHELL_BANNER_ROWS] = {
    " .------------------------.",
    " | A                      |",
    " |         .d88b.         |",
    " |        d888888b        |",
    " |        Y888888P        |",
    " |   .d88b. Y88P .d88b.   |",
    " |  d8888888b88d8888888b  |",
    " |  Y8888888P88Y8888888P  |",
    " |   \"Y88P\"  88  \"Y88P\"   |",
    " |          d88b          |",
    " |        d888888b        |",
    " |                      A |",
    " '------------------------'",
};

#define GAP "   "   // between the card and the info

void kshell_banner(const char *const info[], size_t count,
                   void (*emit)(void *ctx, const char *text, size_t len), void *ctx)
{
    for (size_t row = 0; row < KSHELL_BANNER_ROWS; row++) {
        const char *text = "";
        if (row >= KSHELL_BANNER_INFO_ROW && row - KSHELL_BANNER_INFO_ROW < count)
            text = info[row - KSHELL_BANNER_INFO_ROW];

        char line[160];
        int n = *text ? snprintf(line, sizeof line, "%s" GAP "%s\n", card[row], text)
                      : snprintf(line, sizeof line, "%s\n", card[row]);
        if (n < 0)
            continue;
        if ((size_t)n >= sizeof line) {   // an over-long info line is cut, keeping the '\n'
            n = sizeof line - 1;
            line[n - 1] = '\n';
        }
        emit(ctx, line, (size_t)n);
    }
}

bool kshell_banner_date(const char *c_date, char out[11])
{
    static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    char month[4];
    int day, year;
    out[0] = '\0';
    if (sscanf(c_date, "%3s %d %d", month, &day, &year) != 3 || strlen(month) != 3)
        return false;
    const char *found = strstr(months, month);
    if (found == NULL || (found - months) % 3 != 0 || day < 1 || day > 31 || year < 0 || year > 9999)
        return false;
    // Values are range-checked above; the % only tells the compiler they fit.
    unsigned m = (unsigned)(found - months) / 3 + 1;
    snprintf(out, 11, "%04u-%02u-%02u", (unsigned)year % 10000, m % 100, (unsigned)day % 100);
    return true;
}
