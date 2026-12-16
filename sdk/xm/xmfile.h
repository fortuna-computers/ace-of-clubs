// XM reader (16.39c): opens a FastTracker 2 module (or one in memory), plays it
// with the vendored libxm replayer (README.ace) and hands out 16-bit signed
// stereo frames at 44100 Hz, with a length and a seek. Same shape as <mod.h>.
// Reader only: playback is the caller's job. Add ACE_XM (the library's
// sources) to the program's sources. Several XMs can be open in one process.
#ifndef ACE_XMFILE_H
#define ACE_XMFILE_H

#include <stddef.h>
#include <stdint.h>

#define XMF_RATE         44100
#define XMF_MAX_BYTES    (8u << 20)   // larger files are refused (EFBIG)
#define XMF_HEADER_BYTES 60

typedef struct xmf xmf_t;

typedef struct {
    uint32_t rate;          // always XMF_RATE
    int      channels;      // always 2 (what xmf_read gives)
    uint32_t frames;        // song length in frames (one pass, no loop); see xmf_open
    int      xm_channels;   // the module's own channels, 1..32
    char     title[21];     // module name, NUL-terminated, trailing spaces cut
} xmf_info_t;

// True if the first len bytes of a file (XMF_HEADER_BYTES are enough) are the
// header of an XM libxm plays: "Extended Module: " at offset 0, 0x1A at 37 and
// version 1.04. Touches no state.
int xmf_sniff(const void *header, size_t len);

// A file cut short in its patterns or samples opens, the missing data silent (libxm reads
// past the end as zeros); a cut header does not. NULL and errno: EINVAL not an XM libxm accepts, or
// a song over an hour;
// EFBIG over XMF_MAX_BYTES; ENOMEM; or open/read's own errors. info may be NULL.
// The file is read, loaded into libxm's own memory and closed: nothing of it
// is kept, so the file may change afterwards. The length is found by playing
// the song once, silently, at a low rate, so it is within about 1 ms and
// opening takes a small fraction of the song's length.
xmf_t *xmf_open(const char *path, xmf_info_t *info);

// As xmf_open, from memory; buf is not kept after the call returns.
xmf_t *xmf_open_mem(const void *buf, size_t len, xmf_info_t *info);

// Up to nframes stereo frames (2 int16_t each) into out. Returns the frames
// read, 0 at the end of the song (it does not loop: seek to 0 to replay).
long xmf_read(xmf_t *x, int16_t *out, size_t nframes);

// Clamped to info.frames; accurate to about 1 ms (the song is replayed
// silently at a low rate up to the point). 0.
int xmf_seek(xmf_t *x, uint32_t frame);

// The frame the next xmf_read gives.
uint32_t xmf_tell(const xmf_t *x);

void xmf_close(xmf_t *x);   // NULL is fine

#endif
