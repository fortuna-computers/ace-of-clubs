// Notepad's file I/O (host-tested with real temporary files).
#ifndef NP_FILE_H
#define NP_FILE_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    char *text;     // malloc'd, NUL-ended, "\n" line ends
    bool crlf;      // the file used "\r\n"
} np_doc;

// Reads path. 0 on success (d->text owned by the caller); -1 with errno
// ENOENT when the file doesn't exist (err untouched: a new file), or -1 with
// err = a message for the user ("too big", "not a text file (byte N)", the
// strerror text).
int np_load(const char *path, np_doc *d, char *err, size_t errsize);

// Writes text (with "\r\n" line ends when crlf), truncating path. 0, or -1
// with err = the message.
int np_save(const char *path, const char *text, bool crlf, char *err, size_t errsize);

#endif
