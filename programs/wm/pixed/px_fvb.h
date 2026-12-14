// px_fvb: FVB files (the card's 4 bpp image format, version 1).
// Format: ../fortuna-graphics-card/doc/modules/images.md
#ifndef PX_FVB_H
#define PX_FVB_H

#include "px_image.h"

// Decode a whole FVB file into *im (a new image: the caller frees it).
// err gets a short reason ("not an FVB file", "data too short", ...).
// 0, or -1 (im untouched).
int px_fvb_decode(const uint8_t *buf, size_t n, px_image *im, char *err, size_t errsize);

// Encode as version 1, raw or RLE, whichever is smaller (raw on a tie).
// *out is malloc'd. 0, or -1 with errno ENOMEM.
int px_fvb_encode(const px_image *im, uint8_t **out, size_t *n);

// Whole-file load and save around the two above (px_file.c). err names the
// reason (strerror's text, or decode's). Load refuses a file over the raw
// maximum (9 + 320 * 480 bytes) before reading it.
int px_load(const char *path, px_image *im, char *err, size_t errsize);
int px_save(const char *path, const px_image *im, char *err, size_t errsize);

#endif
