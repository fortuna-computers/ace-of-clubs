// WAV reader (11.10a): opens a WAV file or a WAV in memory and hands out
// 16-bit signed interleaved frames, mono or stereo, at the file's rate.
// Reader only: playback (pcm fd, pause, position) is the caller's job.
// Add ACE_WAV (the library's source) to the program's sources.
#ifndef ACE_WAV_H
#define ACE_WAV_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct wav wav_t;

typedef struct {
    uint32_t rate;          // 8000..48000 Hz
    int      channels;      // 1 or 2, after narrowing (what wav_read gives)
    uint32_t frames;        // total frames (from the data size, or the file's end)
    int      src_bits;      // the file's: 8, 16, 24, 32
    bool     src_float;     // the file holds IEEE float samples
    int      src_channels;  // the file's channel count (1..)
} wav_info_t;

// NULL and errno: EINVAL not a WAV / malformed, ENOTSUP an encoding or rate
// it can't read, ENOMEM, or open/read's own errors. info may be NULL.
wav_t *wav_open(const char *path, wav_info_t *info);

// buf must stay valid until wav_close; it is not copied.
wav_t *wav_open_mem(const void *buf, size_t len, wav_info_t *info);

// Up to nframes frames (info.channels int16_t each) into out. Returns the
// frames read, 0 at the end, -1 and errno (a read error).
long wav_read(wav_t *w, int16_t *out, size_t nframes);

// To frame (clamped to info.frames). 0, or -1 and errno.
int wav_seek(wav_t *w, uint32_t frame);

// The next frame wav_read gives.
uint32_t wav_tell(const wav_t *w);

void wav_close(wav_t *w);   // NULL is fine

#endif
