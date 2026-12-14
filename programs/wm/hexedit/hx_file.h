// Hex editor's file I/O (host-tested with real temporary files).
#ifndef HX_FILE_H
#define HX_FILE_H

#include <stddef.h>
#include <stdint.h>

// Reads path whole. 0 (*data malloc'd, owned by the caller; may be NULL when
// *n is 0), or -1: errno ENOENT with err untouched (a new file), else err
// holds a message for the user (too big: EFBIG).
int hx_load(const char *path, uint8_t **data, size_t *n, char *err, size_t errsize);

// Writes n bytes, truncating path. 0, or -1 with err = the message.
int hx_save(const char *path, const uint8_t *data, size_t n, char *err, size_t errsize);

#endif
