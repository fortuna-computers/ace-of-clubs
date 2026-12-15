// httpd's folder listing (task 8.6b2): a folder's entries in, an HTML page out, without
// I/O. Host-tested.
#pragma once
#include <stddef.h>
#include <time.h>

typedef struct {
    char *name;
    int is_dir;
    unsigned long size;   // files only
    time_t mtime;
} httpd_entry_t;

// A growing malloc'ed buffer. oom is set (and the text cut) when it cannot grow.
typedef struct {
    char *data;
    size_t len, cap;
    int oom;
} httpd_buf_t;

void httpd_buf_add(httpd_buf_t *b, const char *s, size_t n);
void httpd_buf_printf(httpd_buf_t *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void httpd_buf_free(httpd_buf_t *b);

// Sorts the n entries (folders first, then by name) and appends the page of folder path
// (its decoded request path, ending in '/') to out. css and js (NULL: none) are the page's
// style and script, inlined once. <body> carries data-path and data-writable (0 for "/" and
// /sys) for the script. Returns 0, or -1 if out ran out of memory.
int httpd_list(const char *path, httpd_entry_t *e, size_t n, const char *css, const char *js,
               httpd_buf_t *out);

// "0 B", "1023 B", "1.0 KB", "5.0 MB" (at most 16 bytes with the NUL).
void httpd_size_text(unsigned long size, char *out, size_t outsz);
