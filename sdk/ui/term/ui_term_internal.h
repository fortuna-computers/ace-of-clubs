// What the terminal widget's files share (ui_term.h is the interface).
// - ui_term.c: the widget proc, libvterm's callbacks, painting.
// - ui_term_colors.c: libvterm colors to the card's palette.
// - ui_term_keys.c: keys to libvterm.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <vterm.h>

#include "ui.h"

// Card palette entries the terminal uses by name.
enum {
    TERM_BLACK = 0,
    TERM_SKY_BLUE = 5,   // gray, by default
    TERM_LIME = 6,       // the cursor
    TERM_WHITE = 15,
};

// ANSI color 0..15 to card color; gray is the card color for ANSI 8.
uint8_t ui_term__ansi(uint8_t index, uint8_t gray);
// Any other color (256-color index already turned into RGB, or true color): the
// nearest card color; grays to black, gray (the card color given) or white.
uint8_t ui_term__rgb(uint8_t r, uint8_t g, uint8_t b, uint8_t gray);

// A key down to libvterm, which calls the output callback with its bytes.
void ui_term__key(VTerm *vt, const ui_key *k);
