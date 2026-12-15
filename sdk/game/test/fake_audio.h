// A fake audio backend for the game library's host tests (game_audio_backend.h):
// it records every call and can make them fail.
#pragma once

#include <stddef.h>
#include <stdint.h>

typedef enum { FA_PLAY, FA_SET, FA_RELEASE, FA_BEEP } fa_kind;
typedef struct {
    fa_kind kind;
    int prio, wave, handle;
    uint32_t hz;
    int level;
    int has_env;            // play: an envelope was passed (not NULL)
} fa_call;

void fa_reset(void);
int fa_count(void);
const fa_call *fa_get(int i);
void fa_fail(fa_kind kind, int err);    // that kind fails from now on with err (0: stops failing)

// The PCM stream (9.17h3): what ga_pcm_write received, as stereo frames.
void fa_pcm_fail(int err);                      // ga_pcm_open fails with err (0: works)
int fa_pcm_opens(void);
int fa_pcm_closes(void);
size_t fa_pcm_frames(void);                     // frames written since fa_reset
const int16_t *fa_pcm_data(void);               // 2 samples per frame (the first 64K frames)
