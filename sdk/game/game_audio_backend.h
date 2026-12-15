// The game library's only contact with <ace/audio.h> (task 9.17h): the beep
// and the synthesizer. The real one is game_audio_ace.c; the host tests link
// test/fake_audio.c, which records the calls and can make them fail. Calls
// return -1 and errno like the kernel's (ESTALE: the note ended or was stolen).
// The clock is gb_now_us() (game_backend.h), which the host tests control.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <ace/audio.h>

bool ga_threaded(void);     // true: game_open starts the audio thread (the host tests drive the step themselves)
int ga_beep(void);
int ga_synth_play(int prio, int wave, const ace_adsr_t *env, uint32_t hz, int level);
int ga_synth_set(int handle, uint32_t hz, int level);
int ga_synth_release(int handle);

// The one PCM stream of the game (9.17h3): 44.1 kHz, 16-bit, stereo. Open at
// the first sound load; closed by game_close. ga_pcm_open: 0, or -1 and errno
// (EBUSY both streams taken, ENODEV no audio). ga_pcm_write blocks while the
// kernel's buffer is full; 0, or -1 and errno.
int ga_pcm_open(void);
int ga_pcm_write(const int16_t *frames, size_t nframes);
void ga_pcm_close(void);
