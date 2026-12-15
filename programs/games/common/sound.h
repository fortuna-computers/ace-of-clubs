// Sound for the games (task 9.4e): the game library's audio with a mute (the
// M key, not saved). Errors are logged once, then ignored: a game plays on
// without sound.
#pragma once

#include <stdbool.h>

#include <game.h>

void snd_sfx(const game_sfx *s);    // game_sfx_play unless muted
void snd_tune(const char *mml);     // game_music_mml(mml, true); a parse error is logged (a bug)
void snd_tune_once(const char *mml); // same, not looping
void snd_stop_tune(void);           // game_music_stop
void snd_toggle_mute(void);         // the M key: flips the mute, game_audio_pause(muted)
void snd_pause(bool paused);        // P and focus loss: game_audio_pause(paused || muted)
bool snd_muted(void);
