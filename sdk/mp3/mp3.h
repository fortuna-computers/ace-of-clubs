// MP3 reader (11.11b): opens an MP3 file (or one in memory) and hands out
// 16-bit signed interleaved frames, mono or stereo, at the file's rate. Same
// shape as <wav.h>. Reader only: playback is the caller's job. Add ACE_MP3
// (the library's source) to the program's sources. The decoder (minimp3)
// needs about 18 KB of stack: run it in a thread or program with 32 KB.
#ifndef ACE_MP3_H
#define ACE_MP3_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct mp3 mp3_t;

typedef struct {
    uint32_t rate;      // 8000..48000 Hz (from the first frame)
    int      channels;  // 1 or 2
    uint32_t frames;    // total frames (samples per channel): exact with a
                        // Xing/Info header, else estimated (constant bitrate)
    int      kbps;      // average bitrate: Xing bytes*8/duration, else the first frame's
    bool     vbr;       // a Xing header (not "Info") was found
    bool     exact;     // frames came from a Xing/Info frame count
} mp3_info_t;

// NULL and errno: EINVAL no MPEG Layer III frame in the first 64 KB after an
// ID3v2 tag, ENOMEM, or open/read's own errors. info may be NULL.
mp3_t *mp3_open(const char *path, mp3_info_t *info);

// buf must stay valid until mp3_close; it is not copied.
mp3_t *mp3_open_mem(const void *buf, size_t len, mp3_info_t *info);

// Up to nframes frames (info.channels int16_t each) into out. Returns the
// frames read, 0 at the end, -1 and errno (a read error).
long mp3_read(mp3_t *m, int16_t *out, size_t nframes);

// To frame (clamped to info.frames), by the Xing table or proportionally;
// accurate to a few MP3 frames. 0, or -1 and errno.
int mp3_seek(mp3_t *m, uint32_t frame);

// The next frame mp3_read gives.
uint32_t mp3_tell(const mp3_t *m);

void mp3_close(mp3_t *m);   // NULL is fine

#endif
