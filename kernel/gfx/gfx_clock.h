// The gpu.clock_khz setting: a link clock that overrides the card's advertised one.
#pragma once

#include <stdbool.h>
#include <stdint.h>

// Parse a clock in kHz: decimal digits only, 100..80000 (what gpu_set_clock
// accepts). False for anything else ("", "abc", "99", "80001", "8000x").
bool gfx_parse_clock_khz(const char *text, uint32_t *khz);
