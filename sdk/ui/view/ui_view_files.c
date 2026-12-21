// ui_view_images_from_files (17.6d): answers a Markdown view's UI_IMAGE requests
// from files. Kept apart from the widget so the widget does no I/O (and so only
// programs that call it pull in <image.h>'s decoders, through ACE_UI_VIEW).
#include "ui_view.h"

#include <ace/path.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "image.h"
#include "ui_internal.h"

#define MAX_FILE (4 * 1024 * 1024)

typedef struct {
    char *base;
} files_state;

// "x://...": letters, digits, + - . after a first letter, then "://".
static bool has_scheme(const char *s)
{
    if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z')))
        return false;
    s++;
    while ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') ||
           *s == '+' || *s == '-' || *s == '.')
        s++;
    return strncmp(s, "://", 3) == 0;
}

// The whole file in a malloc'd buffer, or NULL and errno.
static void *read_file(const char *path, size_t *n)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return NULL;
    struct stat st;
    if (fstat(fd, &st) < 0 || !S_ISREG(st.st_mode) || st.st_size <= 0 || st.st_size > MAX_FILE) {
        int e = errno != 0 ? errno : (st.st_size > MAX_FILE ? EFBIG : EINVAL);
        if (S_ISDIR(st.st_mode))
            e = EISDIR;
        close(fd);
        errno = e;
        return NULL;
    }
    size_t size = (size_t)st.st_size, got = 0;
    unsigned char *buf = malloc(size);
    while (buf != NULL && got < size) {
        ssize_t r = read(fd, buf + got, size - got);
        if (r <= 0) {
            free(buf);
            buf = NULL;
            errno = r < 0 ? errno : EIO;
            break;
        }
        got += (size_t)r;
    }
    int e = errno;
    close(fd);
    if (buf == NULL && e == 0)
        e = ENOMEM;
    if (buf == NULL)
        errno = e;
    *n = got;
    return buf;
}

// Reads the picture a src names; its conversion is the view's (ui_view_set_image_data).
static void *read_src(files_state *st, const ui_view_image_req *r, size_t *len)
{
    char path[PATH_MAX];
    if (has_scheme(r->src)) {
        errno = EPROTONOSUPPORT;
        return NULL;
    }
    if (!ace_path_resolve(st->base, r->src, path, sizeof path)) {
        errno = ENAMETOOLONG;
        return NULL;
    }
    return read_file(path, len);
}

static void on_image(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    const ui_view_image_req *r = arg;
    size_t n;
    void *data = read_src(user, r, &n);
    if (data == NULL) {
        fprintf(stderr, "ui_view: image %s: %s\n", r->src, strerror(errno));
        ui_view_image_failed(w, r->index);
        return;
    }
    if (ui_view_set_image_data(w, r->index, data, n) < 0) {
        fprintf(stderr, "ui_view: image %s: %s\n", r->src, strerror(errno));
        ui_view_image_failed(w, r->index);
    }
    free(data);
}

static void on_destroyed(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    files_state *st = user;
    free(st->base);
    free(st);
}

// The state an earlier call left on w (its UI_DESTROYED handler's user), or NULL.
static files_state *find_state(ui_widget *w)
{
    for (int i = 0; i < w->nhandlers; i++)
        if (w->handlers[i].event == UI_DESTROYED && w->handlers[i].cb == on_destroyed)
            return w->handlers[i].user;
    return NULL;
}

int ui_view_images_from_files(ui_widget *w, const char *base_dir)
{
    if (w == NULL) {
        errno = EINVAL;
        return -1;
    }
    files_state *st = find_state(w);
    if (base_dir == NULL) {
        // Off: the state stays (freed with the widget) so a later call reuses it.
        return ui_on(w, UI_IMAGE, NULL, NULL);
    }
    char *base = strdup(base_dir);
    if (base == NULL) {
        errno = ENOMEM;
        return -1;
    }
    if (st != NULL) {
        free(st->base);
        st->base = base;
        return ui_on(w, UI_IMAGE, on_image, st);
    }
    st = calloc(1, sizeof *st);
    if (st == NULL) {
        free(base);
        errno = ENOMEM;
        return -1;
    }
    st->base = base;
    if (ui_on(w, UI_DESTROYED, on_destroyed, st) < 0 || ui_on(w, UI_IMAGE, on_image, st) < 0) {
        ui_on(w, UI_DESTROYED, NULL, NULL);
        free(base);
        free(st);
        return -1;
    }
    return 0;
}
