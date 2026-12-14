// Private to kernel/audio/: the PCM streams' hooks into audio_init().
#pragma once

#include <stdint.h>

#include "esp_err.h"

// Allocate the rings and register the "pcm" source (before the mixer task starts).
esp_err_t pcm_add_source(void);

// After the mixer task exists: let audio_pcm_open through.
void pcm_init(void);

// For audio_stats(): streams open or draining, and frames played as silence.
int pcm_open_count(void);
uint32_t pcm_underrun_count(void);
