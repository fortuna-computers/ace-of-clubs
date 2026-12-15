// Ace of Clubs: sound. The kernel mixes every source (beep, and later the
// synthesizer and PCM streams) into one output, so programs never fight over it.
// Every call returns -1 and sets errno on failure.
#pragma once

// Plays the system beep (880 Hz, 100 ms) and returns at once. A beep requested
// while one plays starts it over. The master volume applies.
// ENODEV: there is no audio (the mixer did not start at boot).
int ace_beep(void);

// The master volume, 0-100. ENODEV: there is no audio.
int ace_audio_volume(void);

// Sets the master volume, 0-100 (quiet to full). It applies at once and is
// saved on the SD card about a second after the last change. EINVAL: out of
// range. ENODEV: there is no audio.
int ace_audio_set_volume(int v);

// 1 when the speaker plays, 0 when it is off (the headphones always play).
// ENODEV: there is no audio.
int ace_audio_speaker(void);

// Switches the speaker: on 1, off 0; saved on the SD card about a second
// later. EINVAL: on is not 0 or 1. ENODEV: there is no audio.
int ace_audio_set_speaker(int on);

// --- Synthesizer: 16 channels mixed by the kernel. Each note has a waveform
// and an ADSR envelope; the kernel owns the notes, so ending the program
// releases them.

#include <stdint.h>

#define ACE_SYNTH_CHANNELS 16

// Waveforms.
enum { ACE_SYNTH_SQUARE, ACE_SYNTH_SINE, ACE_SYNTH_TRIANGLE, ACE_SYNTH_NOISE };

// Priorities. A LOW note fails with EBUSY when all channels are taken; a HIGH
// note steals the channel of a releasing note, else the oldest LOW, else the
// oldest HIGH.
enum { ACE_SYNTH_LOW, ACE_SYNTH_HIGH };

#define ACE_SYNTH_HZ_MIN   20
#define ACE_SYNTH_HZ_MAX   20000
#define ACE_SYNTH_TIME_MAX 10000   // ms, each of attack, decay and release

// Envelope: the level rises to the note's level in attack_ms, falls to
// sustain (0-100, % of the level) in decay_ms, holds until ace_synth_release,
// then falls to 0 in release_ms. A time of 0 jumps. With sustain 0 the note
// ends by itself after the decay.
typedef struct {
    uint16_t attack_ms, decay_ms, release_ms;
    uint8_t  sustain;
} ace_adsr_t;

// Starts a note of frequency hz and level 0-100 (100 is full scale) and
// returns its handle (>= 16). env NULL means the default (attack 5 ms,
// decay 0, sustain 100 %, release 50 ms).
// EINVAL: a bad prio, wave, hz, level, time or sustain. EBUSY: LOW priority
// and no free channel. ENODEV: there is no audio.
int ace_synth_play(int prio, int wave, const ace_adsr_t *env, uint32_t hz, int level);

// Changes a playing note's frequency (at once, without a click) and level
// (ramped over the next block). Allowed while it releases.
// EINVAL: a bad handle, hz or level. EPERM: the note is another process's.
// ESTALE: the note ended or its channel was stolen.
int ace_synth_set(int handle, uint32_t hz, int level);

// Starts the note's release. Errors as ace_synth_set; ESTALE also when it is
// already releasing.
int ace_synth_release(int handle);

// --- PCM streams: a write-only fd that plays raw samples. At most 2 at once.

// Opens a stream of rate Hz (8000-48000), bits 8 (unsigned) or 16 (signed,
// little endian) and channels 1 or 2, and returns its fd. The kernel converts
// to 44.1 kHz stereo; write blocks while its ~186 ms buffer is full. With
// O_NONBLOCK (fcntl) write takes what fits, or fails with EAGAIN; poll reports
// POLLOUT when a quarter of the buffer is free. close returns at once and
// what is queued plays out. read fails with EBADF, lseek with ESPIPE. Samples
// are full scale before the master volume.
// EINVAL: a bad rate, bits or channels. EBUSY: both streams are taken (a
// closed one counts until it has played out). ENODEV: there is no audio.
// EMFILE: no free fd.
int ace_pcm_open(uint32_t rate, int bits, int channels);
