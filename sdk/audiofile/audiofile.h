// <audiofile.h>: one reader over WAV (<wav.h>), MP3 (<mp3.h>), XM (<xmfile.h>) and MOD (<mod.h>) files (11.11c, 16.39d).
// The format is found by the first bytes; the file name is ignored.
#ifndef ACE_AUDIOFILE_H
#define ACE_AUDIOFILE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct af af_t;

typedef enum { AF_WAV, AF_MP3, AF_MOD, AF_XM } af_type_t;

typedef struct {
    af_type_t type;
    uint32_t  rate;          // Hz
    int       channels;      // 1 or 2 (what af_read gives)
    uint32_t  frames;        // total frames; for an MP3 it may be an estimate (exact false)
    bool      exact;         // WAV and MOD: always true; XM: within a few ms
    int       src_bits;      // WAV only (0 for MP3)
    bool      src_float;     // WAV only
    int       src_channels;  // WAV: the file's; MP3: = channels
    int       kbps;          // MP3 only (0 otherwise)
    int       mod_channels;  // MOD and XM: the tracker module's own channels (1..16, 1..32); else 0
} af_info_t;

// Opens path. "RIFF"....."WAVE" is WAV; "ID3" or an MPEG frame sync is MP3;
// "Extended Module: " is XM; a MOD signature at offset 1080 is MOD;
// anything else fails with errno EINVAL. Otherwise the readers' errors.
af_t *af_open(const char *path, af_info_t *info);
af_t *af_open_mem(const void *buf, size_t len, af_info_t *info);

// Up to nframes frames of 16-bit samples (info.channels per frame); 0 at the
// end, -1 on error (errno set).
long af_read(af_t *a, int16_t *out, size_t nframes);
int af_seek(af_t *a, uint32_t frame);       // 0, or -1 with errno
uint32_t af_tell(const af_t *a);            // the frame af_read returns next
void af_close(af_t *a);                     // NULL is fine

#endif
