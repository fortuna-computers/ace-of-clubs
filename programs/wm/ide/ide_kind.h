// ide_kind.h -- what a file opens in.
#ifndef IDE_KIND_H
#define IDE_KIND_H
#include <stddef.h>

typedef enum { IDE_KIND_LUA, IDE_KIND_TEAL, IDE_KIND_C, IDE_KIND_MARKDOWN, IDE_KIND_TEXT, IDE_KIND_BINARY } ide_kind;
#define IDE_KIND_HEAD 4096        // bytes of the file the caller reads for the check

// By extension (case-insensitive: .lua, .tl (and .d.tl), .c/.h, .md/.markdown), else TEXT; BINARY when the
// head (the first n <= IDE_KIND_HEAD bytes) has a NUL or invalid UTF-8, whatever the
// extension. A sequence cut by the end of the head is not invalid.
ide_kind ide_file_kind(const char *name, const void *head, size_t n);

#endif
