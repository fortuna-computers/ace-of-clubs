#include "px_undo.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "px_tools.h"

enum kind { K_PIXELS, K_FLIP, K_TRANSPARENT, K_CANVAS };

typedef struct {
    enum kind kind;
    px_rect r;            // K_PIXELS
    bool horizontal;      // K_FLIP
    uint8_t transparent;  // K_TRANSPARENT: the index to switch to
    int w, h, color;      // K_CANVAS: the size to switch to, fill for new area
    uint8_t *data;        // K_PIXELS: the pixels to swap in; K_CANVAS: the whole
                          // image of w x h, or NULL when current pixels suffice
    size_t nbytes;
} step;

typedef struct { step *v; int n, cap; } list;

struct px_undo {
    list undo, redo;
    size_t bytes;   // saved pixels in the undo list
};

static size_t packed_size(size_t pixels) { return (pixels + 1) / 2; }

static uint8_t nibble_get(const uint8_t *p, size_t i)
{
    return i % 2 == 0 ? p[i / 2] >> 4 : p[i / 2] & 0x0F;
}

static void nibble_put(uint8_t *p, size_t i, uint8_t v)
{
    if (i % 2 == 0)
        p[i / 2] = (uint8_t)((p[i / 2] & 0x0F) | v << 4);
    else
        p[i / 2] = (uint8_t)((p[i / 2] & 0xF0) | v);
}

static uint8_t *pack_rect(const px_image *im, px_rect r)
{
    uint8_t *d = calloc(packed_size((size_t)r.w * r.h), 1);
    if (!d)
        return NULL;
    size_t i = 0;
    for (int y = r.y; y < r.y + r.h; y++)
        for (int x = r.x; x < r.x + r.w; x++)
            nibble_put(d, i++, im->pix[(size_t)y * im->w + x]);
    return d;
}

static void drop(list *l)
{
    for (int i = 0; i < l->n; i++)
        free(l->v[i].data);
    l->n = 0;
}

static int push(list *l, const step *s)
{
    if (l->n == l->cap) {
        int cap = l->cap ? l->cap * 2 : 16;
        step *v = realloc(l->v, (size_t)cap * sizeof *v);
        if (!v)
            return -1;
        l->v = v;
        l->cap = cap;
    }
    l->v[l->n++] = *s;
    return 0;
}

// Over a limit: drop the oldest steps, but never the newest.
static void evict(px_undo *u)
{
    int gone = 0;
    while (u->undo.n - gone > 1 &&
           (u->undo.n - gone > PX_UNDO_STEPS || u->bytes > PX_UNDO_BYTES)) {
        u->bytes -= u->undo.v[gone].nbytes;
        free(u->undo.v[gone].data);
        gone++;
    }
    if (gone) {
        memmove(u->undo.v, u->undo.v + gone, (size_t)(u->undo.n - gone) * sizeof(step));
        u->undo.n -= gone;
    }
}

// Record a finished step as the newest undo step. Takes s->data on success.
static int record(px_undo *u, const step *s)
{
    if (push(&u->undo, s) < 0) {
        free(s->data);
        errno = ENOMEM;
        return -1;
    }
    drop(&u->redo);
    u->bytes += s->nbytes;
    evict(u);
    return 0;
}

px_undo *px_undo_new(void)
{
    return calloc(1, sizeof(px_undo));
}

void px_undo_clear(px_undo *u)
{
    drop(&u->undo);
    drop(&u->redo);
    u->bytes = 0;
}

void px_undo_free(px_undo *u)
{
    if (!u)
        return;
    px_undo_clear(u);
    free(u->undo.v);
    free(u->redo.v);
    free(u);
}

int px_undo_pixels(px_undo *u, const px_image *old, px_rect r)
{
    int x1 = r.x + r.w, y1 = r.y + r.h;
    if (r.x < 0) r.x = 0;
    if (r.y < 0) r.y = 0;
    if (x1 > old->w) x1 = old->w;
    if (y1 > old->h) y1 = old->h;
    r.w = x1 - r.x;
    r.h = y1 - r.y;
    if (r.w <= 0 || r.h <= 0)
        return 0;
    step s = {.kind = K_PIXELS, .r = r};
    s.data = pack_rect(old, r);
    if (!s.data) {
        errno = ENOMEM;
        return -1;
    }
    s.nbytes = packed_size((size_t)r.w * r.h);
    return record(u, &s);
}

int px_undo_flip(px_undo *u, bool horizontal)
{
    step s = {.kind = K_FLIP, .horizontal = horizontal};
    return record(u, &s);
}

int px_undo_transparent(px_undo *u, uint8_t old_index)
{
    step s = {.kind = K_TRANSPARENT, .transparent = old_index};
    return record(u, &s);
}

int px_undo_canvas(px_undo *u, const px_image *before, int new_w, int new_h, int color)
{
    step s = {.kind = K_CANVAS, .w = before->w, .h = before->h, .color = color};
    if (new_w < before->w || new_h < before->h) {   // pixels get cut: keep them
        s.data = pack_rect(before, (px_rect){0, 0, before->w, before->h});
        if (!s.data) {
            errno = ENOMEM;
            return -1;
        }
        s.nbytes = packed_size((size_t)before->w * before->h);
    }
    return record(u, &s);
}

// Swap the step with the image: afterwards the step holds what reverses what
// was just done. Returns false (nothing changed) on out of memory.
static bool apply(px_image *im, step *s, px_rect *changed)
{
    *changed = (px_rect){0, 0, im->w, im->h};
    switch (s->kind) {
    case K_PIXELS: {
        size_t i = 0;
        for (int y = s->r.y; y < s->r.y + s->r.h; y++)
            for (int x = s->r.x; x < s->r.x + s->r.w; x++, i++) {
                uint8_t *p = &im->pix[(size_t)y * im->w + x];
                uint8_t saved = nibble_get(s->data, i);
                nibble_put(s->data, i, *p);
                *p = saved;
            }
        *changed = s->r;
        return true;
    }
    case K_FLIP:
        px_flip(im, s->horizontal);
        return true;
    case K_TRANSPARENT: {
        uint8_t t = im->transparent;
        im->transparent = s->transparent;
        s->transparent = t;
        return true;
    }
    case K_CANVAS:
        break;
    }

    // Canvas: build the image of the target size, then keep the old one when
    // the change cuts pixels off it.
    px_image n;
    if (px_image_init(&n, s->w, s->h, s->color) < 0)
        return false;
    n.transparent = im->transparent;
    uint8_t *old_data = NULL;
    size_t old_bytes = 0;
    if (im->w > s->w || im->h > s->h) {
        old_data = pack_rect(im, (px_rect){0, 0, im->w, im->h});
        if (!old_data) {
            px_image_free(&n);
            return false;
        }
        old_bytes = packed_size((size_t)im->w * im->h);
    }
    if (s->data) {
        for (size_t i = 0; i < (size_t)n.w * n.h; i++)
            n.pix[i] = nibble_get(s->data, i);
    } else {
        int cw = n.w < im->w ? n.w : im->w, ch = n.h < im->h ? n.h : im->h;
        for (int y = 0; y < ch; y++)
            memcpy(n.pix + (size_t)y * n.w, im->pix + (size_t)y * im->w, cw);
    }
    s->w = im->w;
    s->h = im->h;
    free(s->data);
    s->data = old_data;
    s->nbytes = old_bytes;
    free(im->pix);
    *im = n;
    *changed = (px_rect){0, 0, n.w, n.h};
    return true;
}

// Move the newest step of `from` through apply() onto `to`.
static px_rect move(px_undo *u, px_image *im, list *from, list *to)
{
    px_rect changed = {0, 0, 0, 0};
    if (from->n == 0)
        return changed;
    if (to->n == to->cap) {   // room first, so the step can't be lost half way
        int cap = to->cap ? to->cap * 2 : 16;
        step *v = realloc(to->v, (size_t)cap * sizeof *v);
        if (!v)
            return changed;
        to->v = v;
        to->cap = cap;
    }
    step *s = &from->v[from->n - 1];
    size_t before = s->nbytes;
    if (!apply(im, s, &changed))
        return (px_rect){0, 0, 0, 0};
    if (from == &u->undo)
        u->bytes -= before;
    to->v[to->n++] = *s;
    from->n--;
    if (to == &u->undo) {
        u->bytes += to->v[to->n - 1].nbytes;
        evict(u);
    }
    return changed;
}

px_rect px_undo_undo(px_undo *u, px_image *im)
{
    return move(u, im, &u->undo, &u->redo);
}

px_rect px_undo_redo(px_undo *u, px_image *im)
{
    return move(u, im, &u->redo, &u->undo);
}

bool px_undo_can_undo(const px_undo *u) { return u->undo.n > 0; }
bool px_undo_can_redo(const px_undo *u) { return u->redo.n > 0; }
