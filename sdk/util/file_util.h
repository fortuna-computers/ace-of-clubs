// file_util: file helpers the programs share (16.26b).
#ifndef FILE_UTIL_H
#define FILE_UTIL_H

#include <stddef.h>

// The whole regular file at path in a malloc'd buffer with a '\0' after the last byte
// (*len: the byte count, may be NULL). max: the largest size accepted (0: no limit).
// NULL with errno: the open/read error, EISDIR (not a regular file), EFBIG (over max),
// EIO (shorter than its size), ENOMEM.
char *file_read_all(const char *path, size_t max, size_t *len);

#endif
