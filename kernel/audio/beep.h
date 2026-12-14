// Private to kernel/audio/: the beep source's hooks into audio_init().
#pragma once

#include <stdint.h>

#include "esp_err.h"

// Register the beep source (before the mixer task starts).
esp_err_t beep_add_source(void);

// After the mixer task exists: enable audio_beep and set up the BEEP pin.
void beep_init(void);

// audio_beep calls that played, for audio_stats().
uint32_t beep_count(void);
