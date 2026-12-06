// Memory files: a read-only copy of a buffer, read like a file (fmemopen's
// "r" mode). Plain C, so the host tests run it.
#include "file_own.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct mem_file {
    size_t size;
    size_t pos;
    char data[];
};

static ssize_t mem_read(file_t *f, void *buf, size_t len)
{
    struct mem_file *m = f->u.mem;
    size_t left = m->pos < m->size ? m->size - m->pos : 0;
    size_t n = len < left ? len : left;
    memcpy(buf, m->data + m->pos, n);
    m->pos += n;
    return (ssize_t)n;
}

static ssize_t mem_write(file_t *f, const void *buf, size_t len)
{
    (void)f, (void)buf, (void)len;
    return -EBADF;   // open for reading only
}

// As fmemopen: the position may not go past the end.
static off_t mem_lseek(file_t *f, off_t offset, int whence)
{
    struct mem_file *m = f->u.mem;
    off_t base = whence == SEEK_SET ? 0
               : whence == SEEK_CUR ? (off_t)m->pos
               : whence == SEEK_END ? (off_t)m->size : -1;
    if (base < 0)
        return -EINVAL;
    off_t pos = base + offset;
    if (pos < 0 || pos > (off_t)m->size)
        return -EINVAL;
    m->pos = (size_t)pos;
    return pos;
}

static int mem_close(file_t *f)
{
    free(f->u.mem);
    return 0;
}

static int mem_stat(file_t *f, struct stat *st)
{
    st->st_mode = S_IFREG | 0444;
    st->st_size = (off_t)f->u.mem->size;
    return 0;
}

static const file_ops_t mem_ops = {
    .read = mem_read, .write = mem_write, .lseek = mem_lseek, .close = mem_close,
    .stat = mem_stat,
};

int file_open_mem(const void *buf, size_t size, file_t **out)
{
    struct mem_file *m = malloc(sizeof *m + size);
    file_t *f = m != NULL ? file_new(&mem_ops) : NULL;
    if (f == NULL) {
        free(m);
        return -ENOMEM;
    }
    m->size = size;
    m->pos = 0;
    memcpy(m->data, buf, size);
    f->u.mem = m;
    *out = f;
    return 0;
}
