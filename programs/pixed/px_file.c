// Whole-file load and save of FVB images.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "px_fvb.h"

#define MAX_FILE (9 + (size_t)((PX_MAX_W + 1) / 2) * PX_MAX_H)

static void say(char *err, size_t size, const char *text)
{
    if (err && size)
        snprintf(err, size, "%s", text);
}

int px_load(const char *path, px_image *im, char *err, size_t errsize)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        say(err, errsize, strerror(errno));
        return -1;
    }
    struct stat st;
    if (fstat(fd, &st) < 0) {
        say(err, errsize, strerror(errno));
        close(fd);
        return -1;
    }
    if (st.st_size < 0 || (size_t)st.st_size > MAX_FILE) {
        say(err, errsize, "file is too big for an image");
        close(fd);
        return -1;
    }
    size_t size = (size_t)st.st_size;
    uint8_t *buf = malloc(size ? size : 1);
    if (!buf) {
        say(err, errsize, strerror(ENOMEM));
        close(fd);
        return -1;
    }
    size_t got = 0;
    while (got < size) {
        ssize_t r = read(fd, buf + got, size - got);
        if (r < 0) {
            say(err, errsize, strerror(errno));
            free(buf);
            close(fd);
            return -1;
        }
        if (r == 0)
            break;
        got += (size_t)r;
    }
    close(fd);
    int rc = px_fvb_decode(buf, got, im, err, errsize);
    free(buf);
    return rc;
}

int px_save(const char *path, const px_image *im, char *err, size_t errsize)
{
    uint8_t *buf;
    size_t n;
    if (px_fvb_encode(im, &buf, &n) < 0) {
        say(err, errsize, strerror(errno));
        return -1;
    }
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        say(err, errsize, strerror(errno));
        free(buf);
        return -1;
    }
    size_t put = 0;
    while (put < n) {
        ssize_t w = write(fd, buf + put, n - put);
        if (w <= 0) {
            say(err, errsize, strerror(w < 0 ? errno : EIO));
            close(fd);
            free(buf);
            return -1;
        }
        put += (size_t)w;
    }
    free(buf);
    if (close(fd) < 0) {
        say(err, errsize, strerror(errno));
        return -1;
    }
    return 0;
}
