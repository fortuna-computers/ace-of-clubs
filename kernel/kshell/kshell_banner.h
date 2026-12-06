// kshell's boot banner: the Ace of Clubs card drawn in characters, with
// lines of system information beside it. Pure C (no ESP-IDF), host-tested;
// kshell.c gathers the information.
#pragma once

#include <stddef.h>

#define KSHELL_BANNER_ROWS 13       // rows in the card drawing
#define KSHELL_BANNER_INFO_ROW 2    // card row the first info line sits beside
#define KSHELL_BANNER_INFO_MAX (KSHELL_BANNER_ROWS - KSHELL_BANNER_INFO_ROW)

// Send the banner to emit, one line (ending in '\n') per call: the card on
// the left, info[i] beside card row KSHELL_BANNER_INFO_ROW + i. At most
// KSHELL_BANNER_INFO_MAX info lines are shown; extra ones are dropped.
void kshell_banner(const char *const info[], size_t count,
                   void (*emit)(void *ctx, const char *text, size_t len), void *ctx);

