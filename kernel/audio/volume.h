// The master volume's file and its deferred save (task 11.3d).
#pragma once

#include <stdint.h>

#include "esp_err.h"

// The saved volume, or AUDIO_VOLUME_DEFAULT (a missing file silently, a bad
// one logged).
int volume_load(void);

// Writes v to AUDIO_VOLUME_FILE now (creates /sd/var). ESP_FAIL, logged.
esp_err_t volume_save(int v);

// Starts the save task. initial is the value just loaded: setting the volume
// back to it writes nothing. get returns the current volume. ESP_ERR_NO_MEM
// when the task cannot start.
esp_err_t volume_start_saver(int initial, int (*get)(void));

// The volume changed: save it after 1 s without changes. Never touches the file.
void volume_changed(void);

// Counters: file writes that worked and that failed.
uint32_t volume_saves(void);
uint32_t volume_save_errors(void);
