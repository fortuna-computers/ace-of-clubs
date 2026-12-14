// Images (task 9.17a): FVB files in card slots. Each image keeps a copy of
// its file in memory (PSRAM), so it can be uploaded again when the card
// loses its slots (WM_EV_LOST). Handles are the library's own numbers,
// from 1: the slot behind a handle may change (full screen, 9.17e).
#include "game_internal.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define FVB_HEADER 9

typedef struct {
    bool used;
    int slot;
    uint8_t *data;   // the FVB file
    size_t n;
    int w, h;
} image;

static image *images;   // handle h is images[h - 1]
static int nimages;

// Check an FVB header; the reason when bad, else NULL.
static const char *fvb_check(const uint8_t *p, size_t n, int *w, int *h)
{
    if (n < FVB_HEADER || p[0] != 'F' || p[1] != 'B')
        return "not an FVB file";
    if (p[2] != 1)
        return "unknown FVB version";
    *w = p[3] | p[4] << 8;
    *h = p[5] | p[6] << 8;
    if (*w == 0 || *h == 0)
        return "empty FVB image";
    if (p[8] > 1)
        return "unknown FVB format";
    return NULL;
}

// A free entry (grows the table): its index, or -1.
static int free_entry(void)
{
    for (int i = 0; i < nimages; i++) {
        if (!images[i].used)
            return i;
    }
    image *p = realloc(images, (size_t)(nimages + 16) * sizeof *p);
    if (p == NULL)
        return -1;
    memset(p + nimages, 0, 16 * sizeof *p);
    images = p;
    nimages += 16;
    return nimages - 16;
}

// Upload a copy of fvb; name is for the log. Takes ownership of copy.
static int add(uint8_t *copy, size_t n, const char *name)
{
    int w, h;
    const char *bad = fvb_check(copy, n, &w, &h);
    if (bad) {
        fprintf(stderr, "game: image %s: %s\n", name, bad);
        free(copy);
        errno = EINVAL;
        return -1;
    }
    int i = free_entry();
    if (i < 0) {
        free(copy);
        errno = ENOMEM;
        return -1;
    }
    int slot = gb_image_alloc();
    if (slot < 0) {
        int err = errno;
        fprintf(stderr, "game: image %s: no card slot: %s\n", name, strerror(err));
        free(copy);
        errno = err;
        return -1;
    }
    if (gb_upload(slot, copy, n) < 0) {
        int err = errno;
        fprintf(stderr, "game: image %s: upload failed: %s\n", name, strerror(err));
        gb_image_free(slot);
        free(copy);
        errno = err;
        return -1;
    }
    images[i] = (image){ .used = true, .slot = slot, .data = copy, .n = n, .w = w, .h = h };
    return i + 1;
}

int game_image_upload(const void *fvb, size_t n)
{
    if (fvb == NULL) {
        errno = EINVAL;
        return -1;
    }
    uint8_t *copy = malloc(n ? n : 1);
    if (copy == NULL) {
        errno = ENOMEM;
        return -1;
    }
    memcpy(copy, fvb, n);
    return add(copy, n, "(memory)");
}

int game_image_load(const char *path)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        int err = errno;
        fprintf(stderr, "game: image %s: %s\n", path, strerror(err));
        errno = err;
        return -1;
    }
    struct stat st;
    uint8_t *copy = NULL;
    size_t n = 0;
    int err = 0;
    if (fstat(fd, &st) < 0) {
        err = errno;
    } else if ((copy = malloc(st.st_size ? (size_t)st.st_size : 1)) == NULL) {
        err = ENOMEM;
    } else {
        while (n < (size_t)st.st_size) {
            ssize_t r = read(fd, copy + n, (size_t)st.st_size - n);
            if (r <= 0) {
                err = r < 0 ? errno : EIO;
                break;
            }
            n += (size_t)r;
        }
    }
    close(fd);
    if (err) {
        fprintf(stderr, "game: image %s: %s\n", path, strerror(err));
        free(copy);
        errno = err;
        return -1;
    }
    return add(copy, n, path);
}

static image *lookup(int img)
{
    if (img < 1 || img > nimages || !images[img - 1].used)
        return NULL;
    return &images[img - 1];
}

int game_image_size(int img, int *w, int *h)
{
    image *im = lookup(img);
    if (im == NULL) {
        errno = EBADF;
        return -1;
    }
    if (w)
        *w = im->w;
    if (h)
        *h = im->h;
    return 0;
}

void game_image_free(int img)
{
    image *im = lookup(img);
    if (im == NULL)
        return;
    gb_image_free(im->slot);
    free(im->data);
    *im = (image){ 0 };
}

int gimg_slot(int img)
{
    image *im = lookup(img);
    if (im == NULL) {
        fprintf(stderr, "game: image %d: unknown handle\n", img);
        return -1;
    }
    return im->slot;
}

int gimg_reupload(void)
{
    int failed = 0;
    for (int i = 0; i < nimages; i++) {
        if (images[i].used && gb_upload(images[i].slot, images[i].data, images[i].n) < 0) {
            fprintf(stderr, "game: image %d: upload after LOST failed: %s\n", i + 1, strerror(errno));
            failed++;
        }
    }
    return failed ? -1 : 0;
}

void gimg_free_all(void)
{
    for (int i = 0; i < nimages; i++) {
        if (images[i].used) {
            gb_image_free(images[i].slot);
            free(images[i].data);
        }
    }
    free(images);
    images = NULL;
    nimages = 0;
}
