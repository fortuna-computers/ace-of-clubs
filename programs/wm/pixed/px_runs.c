// px_runs.c: see px_runs.h.
#include "px_runs.h"

void px_row_runs(const uint8_t *row, int n, uint8_t transparent, px_run_cb cb, void *user)
{
    int x = 0;
    while (x < n) {
        int end = x + 1;
        while (end < n && row[end] == row[x])
            end++;
        cb(user, x, end - x, row[x] == transparent ? -1 : row[x]);
        x = end;
    }
}
