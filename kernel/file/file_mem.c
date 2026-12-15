// Memory files: the bytes live in a buffer, not on a disk. Two modes:
// - read-only, a copy of a buffer (fmemopen's "r" mode, file_open_mem);
// - read/write, starting empty and growing up to FILE_TMP_MAX (tmpfile,
//   file_open_tmp).
// Plain C, so the host tests run it.
#include "file_own.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
// In PSRAM: internal RAM is scarce, and a memory file is not speed-critical.
static void *data_realloc(void *p, size_t size)
{
    return heap_caps_realloc(p, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}
#else
#define data_realloc realloc
#endif

#define TMP_FIRST_CAP 1024   // a temporary file's first buffer; it doubles from there

struct mem_file {
    char *data;
    size_t size;
    size_t cap;      // bytes allocated at data
    size_t pos;      // may be past size in a writable file (a gap reads as zeros)
    bool writable;
};

static ssize_t mem_read(file_t *f, void *buf, size_t len)
{
    struct mem_file *m = f->u.mem;
    size_t left = m->pos < m->size ? m->size - m->pos : 0;
    size_t n = len < left ? len : left;
    if (n > 0)
        memcpy(buf, m->data + m->pos, n);
    m->pos += n;
    return (ssize_t)n;
}

// Make room for size bytes, zero-filling past the old size.
static int mem_grow(struct mem_file *m, size_t size)
{
    if (size > m->cap) {
        size_t cap = m->cap > 0 ? m->cap : TMP_FIRST_CAP;
        while (cap < size)
            cap *= 2;
        if (cap > FILE_TMP_MAX)
            cap = FILE_TMP_MAX;
        char *grown = data_realloc(m->data, cap);
        if (grown == NULL)
            return -ENOSPC;
        m->data = grown;
        m->cap = cap;
    }
    if (size > m->size) {
        memset(m->data + m->size, 0, size - m->size);
        m->size = size;
    }
    return 0;
}

// Writes stop at FILE_TMP_MAX: what fits is written, then -EFBIG.
static ssize_t mem_write(file_t *f, const void *buf, size_t len)
{
    struct mem_file *m = f->u.mem;
    if (!m->writable)
        return -EBADF;   // open for reading only
    if (len == 0)
        return 0;
    if (m->pos >= FILE_TMP_MAX)
        return -EFBIG;
    size_t n = len < FILE_TMP_MAX - m->pos ? len : FILE_TMP_MAX - m->pos;
    int err = mem_grow(m, m->pos + n);
    if (err != 0)
        return err;
    memcpy(m->data + m->pos, buf, n);
    m->pos += n;
    return (ssize_t)n;
}

// Read-only, as fmemopen: the position may not go past the end. Writable,
// as a disk file: it may (the next write fills the gap with zeros).
static off_t mem_lseek(file_t *f, off_t offset, int whence)
{
    struct mem_file *m = f->u.mem;
    off_t base = whence == SEEK_SET ? 0
               : whence == SEEK_CUR ? (off_t)m->pos
               : whence == SEEK_END ? (off_t)m->size : -1;
    if (base < 0)
        return -EINVAL;
    off_t pos = base + offset;
    if (pos < 0 || (!m->writable && pos > (off_t)m->size))
        return -EINVAL;
    m->pos = (size_t)pos;
    return pos;
}

static int mem_close(file_t *f)
{
    free(f->u.mem->data);
    free(f->u.mem);
    return 0;
}

static int mem_stat(file_t *f, struct stat *st)
{
    st->st_mode = S_IFREG | (f->u.mem->writable ? 0644 : 0444);
    st->st_size = (off_t)f->u.mem->size;
    return 0;
}

static int mem_truncate(file_t *f, off_t length)
{
    struct mem_file *m = f->u.mem;
    if (!m->writable || length < 0)
        return -EINVAL;
    if (length > FILE_TMP_MAX)
        return -EFBIG;
    if ((size_t)length <= m->size) {
        m->size = (size_t)length;
        return 0;
    }
    return mem_grow(m, (size_t)length);
}

// Memory only: nothing to flush.
static int mem_sync(file_t *f)
{
    (void)f;
    return 0;
}

static const file_ops_t mem_ops = {
    .read = mem_read, .write = mem_write, .lseek = mem_lseek, .close = mem_close,
    .stat = mem_stat, .truncate = mem_truncate, .sync = mem_sync,
};

// A memory file holding m, or -ENOMEM (m and its data freed).
static int mem_open(struct mem_file *m, file_t **out)
{
    file_t *f = m != NULL ? file_new(&mem_ops) : NULL;
    if (f == NULL) {
        if (m != NULL)
            free(m->data);
        free(m);
        return -ENOMEM;
    }
    f->u.mem = m;
    *out = f;
    return 0;
}

int file_open_mem(const void *buf, size_t size, file_t **out)
{
    struct mem_file *m = calloc(1, sizeof *m);
    if (m != NULL && size > 0) {
        m->data = data_realloc(NULL, size);
        if (m->data == NULL) {
            free(m);
            return -ENOMEM;
        }
        memcpy(m->data, buf, size);
        m->size = m->cap = size;
    }
    return mem_open(m, out);
}

int file_open_tmp(file_t **out)
{
    struct mem_file *m = calloc(1, sizeof *m);
    if (m != NULL)
        m->writable = true;
    return mem_open(m, out);
}
