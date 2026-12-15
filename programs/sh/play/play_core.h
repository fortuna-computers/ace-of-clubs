// play's pure parts (11.10b): time and info text, seek arithmetic and the
// key parser. No system calls, so they are tested on the host.
#ifndef PLAY_CORE_H
#define PLAY_CORE_H

#include <stddef.h>
#include <stdint.h>

#include "audiofile.h"

enum { PLAY_KEY_NONE, PLAY_KEY_PAUSE, PLAY_KEY_LEFT, PLAY_KEY_RIGHT, PLAY_KEY_NEXT, PLAY_KEY_QUIT };

// "3:25", or "1:02:03" past an hour; frames at rate.
void play_fmt_time(char *out, size_t n, uint32_t frames, uint32_t rate);

// "44100 Hz, 16-bit, stereo, 3:25" ("float" for a float file); an MP3:
// "44100 Hz, MP3 128 kbps, stereo, 3:25" (with "~" before an estimated length).
void play_fmt_info(char *out, size_t n, const af_info_t *info);

// The frame to seek to: cur moved by delta_s seconds, clamped to [0, frames].
uint32_t play_seek_target(uint32_t cur, int delta_s, uint32_t rate, uint32_t frames);

// One byte of terminal input; returns a PLAY_KEY_*. *st holds the escape
// state between calls (start it at 0).
int play_key_feed(int *st, unsigned char c);

#endif
