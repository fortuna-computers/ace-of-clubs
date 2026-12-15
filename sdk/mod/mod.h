// MOD reader (11.12a): opens a ProTracker module (or one in memory), plays it
// with the vendored micromod replayer and hands out 16-bit signed stereo frames
// at 44100 Hz, with an exact length and a seek. Same shape as <wav.h> and
// <mp3.h>. Reader only: playback is the caller's job. Add ACE_MOD (the
// library's source) to the program's sources.
// micromod keeps its state in globals: one MOD can be open per process.
#ifndef ACE_MOD_H
#define ACE_MOD_H

#include <stddef.h>
#include <stdint.h>

#define MOD_RATE      44100
#define MOD_MAX_BYTES (4u << 20)    // larger files are refused (EFBIG)

typedef struct mod mod_t;

typedef struct {
    uint32_t rate;          // always MOD_RATE
    int      channels;      // always 2 (what mod_read gives)
    uint32_t frames;        // song length in frames, exact
    int      mod_channels;  // the module's own channels, 1..16
    char     title[21];     // song name, NUL-terminated, trailing spaces cut
} mod_info_t;

// NULL and errno: EINVAL not a module micromod accepts (no known signature at
// offset 1080, a file cut before the end of its patterns, or a song over an
// hour); EFBIG over MOD_MAX_BYTES; EBUSY another MOD is open in this process;
// ENOMEM; or open/read's own errors. info may be NULL.
mod_t *mod_open(const char *path, mod_info_t *info);

// True if the first len bytes of a file (1084 are enough) start a module
// micromod accepts: a known signature at offset 1080. Touches no state.
#define MOD_HEADER_BYTES 1084
int mod_sniff(const void *header, size_t len);

// buf must stay valid until mod_close; it is not copied. A buffer shorter
// than the module's full length is EINVAL (mod_open pads cut sample data).
mod_t *mod_open_mem(const void *buf, size_t len, mod_info_t *info);

// Up to nframes stereo frames (2 int16_t each) into out. Returns the frames
// read, 0 at the end of the song (it does not loop: seek to 0 to replay).
long mod_read(mod_t *m, int16_t *out, size_t nframes);

// Clamped to info.frames; lands on the tick boundary at or before frame
// (a tick is 20 ms at the default tempo). 0.
int mod_seek(mod_t *m, uint32_t frame);

// The frame the next mod_read gives.
uint32_t mod_tell(const mod_t *m);

void mod_close(mod_t *m);   // NULL is fine

#endif
