// The MML parser of the game library (task 9.17h2): pure, no audio backend and
// no game state. Dialect: doc/game/audio.md, "Music: MML".
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <ace/audio.h>

#define MML_VOICES     4
#define MML_MAX_EVENTS 4096     // per voice, after the repeats are expanded

typedef struct {
    int64_t  at_us;             // from the start of the tune
    uint8_t  on;                // 1: start a note, 0: release the voice's note
    uint8_t  wave;              // ACE_SYNTH_* (on only)
    uint8_t  has_env;           // env is set (else the synth's default)
    uint8_t  level;             // 0-100, the voice's v (on only)
    uint32_t hz;                // for the noise wave, the noise rate
    ace_adsr_t env;
} mml_event;

typedef struct {
    mml_event *ev;
    int        n;
} mml_voice;

typedef struct {
    mml_voice v[MML_VOICES];
    int       nvoices;
    int64_t   end_us;           // the end of the longest voice, rests included
} mml_tune;

// 0, or -1 with errno EINVAL (bad text) or ENOMEM; err then holds
// "mml: voice V col C: what" (column counted in the voice's own text).
int  mml_parse(const char *text, mml_tune *out, char *err, size_t errlen);
void mml_free(mml_tune *t);
