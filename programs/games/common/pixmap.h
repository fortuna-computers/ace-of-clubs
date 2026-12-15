// Text sprites for the games (task 9.4e): a sprite is written in the C source
// as rows of characters and turned into an FVB image at start-up.
#pragma once

#include <stddef.h>
#include <stdint.h>

// Turns a text sprite into an FVB image (uncompressed, format 0).
// rows: h strings of w chars each; '.' is transparent, '0'-'9' 'a'-'f' are
// palette colors 0-15. The transparent index is the first color the sprite
// does not use (none: EINVAL if a '.' is present). Returns a malloc'd buffer
// (*n its size), or NULL and errno (EINVAL: rows of unequal length, a bad
// char, w or h 0; ENOMEM). Logs "pixmap: row R: ..." on EINVAL.
uint8_t *pixmap_fvb(const char *const *rows, int h, size_t *n);

// Same, uploaded with game_image_upload; the slot, or -1 and errno.
int pixmap_load(const char *const *rows, int h);
