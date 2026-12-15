// The master volume's and the speaker's files and their deferred save (tasks
// 11.3d, 11.8a).
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

// The saved volume, or AUDIO_VOLUME_DEFAULT (a missing file silently, a bad
// one logged).
int volume_load(void);

// Writes v to AUDIO_VOLUME_FILE now (creates /sd/var). ESP_FAIL, logged.
esp_err_t volume_save(int v);

// The saved speaker state (true = on): a missing file silently on, a bad one
// logged and on.
bool speaker_load(void);

// Writes the speaker state to AUDIO_SPEAKER_FILE now. ESP_FAIL, logged.
esp_err_t speaker_save(bool on);

// Starts the save task. initial values are the ones just loaded: setting
// back to them writes nothing. get functions return the current volume and
// the speaker (1 on, 0 off). ESP_ERR_NO_MEM when the task cannot start.
esp_err_t volume_start_saver(int initial, int (*get)(void), int initial_speaker, int (*get_spk)(void));

// The volume or the speaker changed: save it after 1 s without changes. Never touches the file.
void volume_changed(void);

// Counters: file writes that worked and that failed.
uint32_t volume_saves(void);
uint32_t volume_save_errors(void);
