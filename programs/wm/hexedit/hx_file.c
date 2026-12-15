#include "hx_file.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "hx_core.h"

int hx_load(const char *path, uint8_t **data, size_t *n, char *err, size_t errsize)
{
    struct stat st;
    if (stat(path, &st) != 0) {
        if (errno != ENOENT)
            snprintf(err, errsize, "%s", strerror(errno));
        return -1;
    }
    if (st.st_size > HX_MAX) {
        snprintf(err, errsize, "too big (%ld KB; hexedit opens up to %d KB)",
                 (long)((st.st_size + 1023) / 1024), HX_MAX / 1024);
        errno = EFBIG;
        return -1;
    }
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        snprintf(err, errsize, "%s", strerror(errno));
        return -1;
    }
    uint8_t *buf = malloc((size_t)st.st_size + 1);
    if (buf == NULL) {
        close(fd);
        snprintf(err, errsize, "out of memory");
        errno = ENOMEM;
        return -1;
    }
    size_t got = 0;
    while (got < (size_t)st.st_size) {
        ssize_t r = read(fd, buf + got, (size_t)st.st_size - got);
        if (r < 0) {
            snprintf(err, errsize, "%s", strerror(errno));
            close(fd);
            free(buf);
            return -1;
        }
        if (r == 0)
            break;
        got += (size_t)r;
    }
    close(fd);
    *data = buf;
    *n = got;
    return 0;
}

int hx_save(const char *path, const uint8_t *data, size_t n, char *err, size_t errsize)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) {
        snprintf(err, errsize, "%s", strerror(errno));
        return -1;
    }
    int rc = 0;
    size_t done = 0;
    while (done < n) {
        ssize_t w = write(fd, data + done, n - done);
        if (w < 0) {
            snprintf(err, errsize, "%s", strerror(errno));
            rc = -1;
            break;
        }
        done += (size_t)w;
    }
    if (close(fd) != 0 && rc == 0) {
        snprintf(err, errsize, "%s", strerror(errno));
        rc = -1;
    }
    return rc;
}
