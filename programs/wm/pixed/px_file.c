// Whole-file load and save of FVB images. A name ending in .gz is gzipped
// (zlib); loading reads gzipped and plain files alike.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

#include "px_fvb.h"

#define MAX_FILE (9 + (size_t)((PX_MAX_W + 1) / 2) * PX_MAX_H)

static void say(char *err, size_t size, const char *text)
{
    if (err && size)
        snprintf(err, size, "%s", text);
}

// zlib's messages start with "<fd:N>: "; the file name is what the user knows.
static void say_gz_error(gzFile gz, char *err, size_t errsize)
{
    int code = Z_OK;
    const char *msg = gzerror(gz, &code);
    if (code == Z_ERRNO)
        msg = strerror(errno);
    else if (msg && strncmp(msg, "<fd:", 4) == 0 && strstr(msg, ": "))
        msg = strstr(msg, ": ") + 2;
    say(err, errsize, msg && *msg ? msg : "read error");
}

static bool ends_in_gz(const char *path)
{
    size_t len = strlen(path);
    return len >= 3 && strcasecmp(path + len - 3, ".gz") == 0;
}

// Inflates the whole file into buf (at most MAX_FILE + 1 bytes: one past the
// maximum tells "too big" apart). Returns the byte count, or -1 with err set.
static long read_image_bytes(int fd, uint8_t *buf, char *err, size_t errsize)
{
    // zlib closes fd (gzclose); it reads a plain file unchanged.
    gzFile gz = gzdopen(fd, "rb");
    if (!gz) {
        say(err, errsize, strerror(errno ? errno : ENOMEM));
        close(fd);
        return -1;
    }
    int got = gzread(gz, buf, MAX_FILE + 1);
    int code = Z_OK;
    gzerror(gz, &code);
    if (got < 0 || code != Z_OK) {
        say_gz_error(gz, err, errsize);
        gzclose(gz);
        return -1;
    }
    gzclose(gz);
    if ((size_t)got > MAX_FILE) {
        say(err, errsize, "file is too big for an image");
        return -1;
    }
    return got;
}

int px_load(const char *path, px_image *im, char *err, size_t errsize)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        say(err, errsize, strerror(errno));
        return -1;
    }
    uint8_t *buf = malloc(MAX_FILE + 1);
    if (!buf) {
        say(err, errsize, strerror(ENOMEM));
        close(fd);
        return -1;
    }
    long n = read_image_bytes(fd, buf, err, errsize);
    int rc = n < 0 ? -1 : px_fvb_decode(buf, (size_t)n, im, err, errsize);
    free(buf);
    return rc;
}

// Gzipped write of the whole buffer; the fd is closed by gzclose.
static int write_gz(int fd, const uint8_t *buf, size_t n, char *err, size_t errsize)
{
    gzFile gz = gzdopen(fd, "wb6");
    if (!gz) {
        say(err, errsize, strerror(errno ? errno : ENOMEM));
        close(fd);
        return -1;
    }
    if (gzwrite(gz, buf, (unsigned)n) != (int)n) {
        say_gz_error(gz, err, errsize);
        gzclose(gz);
        return -1;
    }
    if (gzclose(gz) != Z_OK) {
        say(err, errsize, strerror(errno ? errno : EIO));
        return -1;
    }
    return 0;
}

static int write_plain(int fd, const uint8_t *buf, size_t n, char *err, size_t errsize)
{
    size_t put = 0;
    while (put < n) {
        ssize_t w = write(fd, buf + put, n - put);
        if (w <= 0) {
            say(err, errsize, strerror(w < 0 ? errno : EIO));
            close(fd);
            return -1;
        }
        put += (size_t)w;
    }
    if (close(fd) < 0) {
        say(err, errsize, strerror(errno));
        return -1;
    }
    return 0;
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
    int rc = ends_in_gz(path) ? write_gz(fd, buf, n, err, errsize)
                              : write_plain(fd, buf, n, err, errsize);
    free(buf);
    return rc;
}
