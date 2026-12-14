#include "np_file.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "np_text.h"

int np_load(const char *path, np_doc *d, char *err, size_t errsize)
{
    struct stat st;
    if (stat(path, &st) != 0) {
        if (errno != ENOENT)
            snprintf(err, errsize, "%s", strerror(errno));
        return -1;
    }
    if (st.st_size > NP_MAX) {
        snprintf(err, errsize, "the file is %ld KB; Notepad opens up to %d KB (try vi)",
                 (long)((st.st_size + 1023) / 1024), NP_MAX / 1024);
        errno = EFBIG;
        return -1;
    }
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        snprintf(err, errsize, "%s", strerror(errno));
        return -1;
    }
    char *buf = malloc((size_t)st.st_size + 1);
    if (buf == NULL) {
        close(fd);
        snprintf(err, errsize, "out of memory");
        errno = ENOMEM;
        return -1;
    }
    size_t n = 0;
    while (n < (size_t)st.st_size) {
        ssize_t r = read(fd, buf + n, (size_t)st.st_size - n);
        if (r < 0) {
            snprintf(err, errsize, "%s", strerror(errno));
            close(fd);
            free(buf);
            return -1;
        }
        if (r == 0)
            break;
        n += (size_t)r;
    }
    close(fd);
    size_t bad;
    if (np_check(buf, n, &bad) != 0) {
        snprintf(err, errsize, "not a text file (byte %zu)", bad);
        free(buf);
        errno = EILSEQ;
        return -1;
    }
    d->crlf = np_is_crlf(buf, n);
    if (d->crlf)
        n = np_strip_cr(buf, n);
    buf[n] = '\0';
    d->text = buf;
    return 0;
}

int np_save(const char *path, const char *text, bool crlf, char *err, size_t errsize)
{
    size_t n = strlen(text);
    char *conv = NULL;
    if (crlf) {
        conv = np_to_crlf(text, &n);
        if (conv == NULL) {
            snprintf(err, errsize, "out of memory");
            return -1;
        }
        text = conv;
    }
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    int rc = 0;
    if (fd < 0) {
        snprintf(err, errsize, "%s", strerror(errno));
        rc = -1;
    } else {
        size_t done = 0;
        while (done < n) {
            ssize_t w = write(fd, text + done, n - done);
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
    }
    free(conv);
    return rc;
}
