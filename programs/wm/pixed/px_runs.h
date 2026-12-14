// px_runs: split a row of pixels into runs, for drawing a row as few rectangles.
#ifndef PX_RUNS_H
#define PX_RUNS_H

#include <stdint.h>

// Called once per run: cells x .. x + len - 1 all have `color`; color -1 is a
// run of transparent cells (the index `transparent`, if it is 0-15).
typedef void (*px_run_cb)(void *user, int x, int len, int color);

// Runs of row[0..n) in order; runs split at every color change. A
// transparent index of PX_NO_TRANSPARENT (255) makes none transparent.
void px_row_runs(const uint8_t *row, int n, uint8_t transparent, px_run_cb cb, void *user);

#endif
