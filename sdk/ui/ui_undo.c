// The undo history of the text field and area (ui_internal.h, task 9.4d1).
// Pure: it stores steps and says which to take back or apply again; ui_edit.c
// changes the text.
//
// Run rules (what joins the last step instead of starting a new one), only
// while that step is "open" (no cursor move, undo or redo since):
// - typing right after the last typed text joins it, except that a blank
//   typed after a non-blank starts the next step ("hello" + " world");
// - a deletion next to the last deletion (Backspace before it, Delete at the
//   same place) joins it;
// - anything else (paste, cut, replace, another place, another kind) is new.
// - hex view typing (UI_UNDO_BYTES, bytes may be blank, and a typed byte may
//   overwrite one): the next byte joins it, as does the second digit of a
//   byte (one byte replacing the last typed one);
// Past UI_UNDO_MAX bytes of stored text the oldest steps go, but the newest
// is always kept.
#include "ui_internal.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

static void free_step(ui_undo_step *s)
{
    free(s->removed);
    free(s->inserted);
}

static bool blank(char c)
{
    return c == ' ' || c == '\t' || c == '\n';
}

// A copy of n bytes, NULL when n is 0; *err set on ENOMEM.
static char *dup_n(const char *p, size_t n, bool *fail)
{
    if (n == 0)
        return NULL;
    char *d = malloc(n);
    if (d == NULL)
        *fail = true;
    else
        memcpy(d, p, n);
    return d;
}

// Drop the steps that were undone.
static void drop_redo(ui_undo *u)
{
    while (u->n > u->done) {
        ui_undo_step *s = &u->steps[--u->n];
        u->bytes -= s->rlen + s->ilen;
        free_step(s);
    }
}

static void trim(ui_undo *u)
{
    int drop = 0;
    size_t bytes = u->bytes;
    while (drop < u->n - 1 && bytes > UI_UNDO_MAX) {
        bytes -= u->steps[drop].rlen + u->steps[drop].ilen;
        free_step(&u->steps[drop]);
        drop++;
    }
    if (drop == 0)
        return;
    memmove(u->steps, u->steps + drop, (size_t)(u->n - drop) * sizeof *u->steps);
    u->n -= drop;
    u->done -= drop;
    u->bytes = bytes;
}

// Whether the new edit extends the last step; if so, merge it in (true), or
// report ENOMEM through *fail.
static bool merge(ui_undo *u, int kind, size_t pos, const char *removed, size_t rlen,
                  const char *inserted, size_t ilen, bool *fail)
{
    if (!u->open || u->done == 0)
        return false;
    ui_undo_step *l = &u->steps[u->done - 1];
    if (kind != l->kind || kind == UI_UNDO_OTHER)
        return false;
    if (kind == UI_UNDO_BYTES) {
        if (rlen == 1 && ilen == 1 && l->ilen > 0 && pos + 1 == l->pos + l->ilen) {
            l->inserted[l->ilen - 1] = inserted[0];   // the second digit: the original is kept
            return true;
        }
        if (pos != l->pos + l->ilen || (rlen != 0 && !(rlen == ilen && l->rlen == l->ilen)))
            return false;
        char *nr = rlen > 0 ? realloc(l->removed, l->rlen + rlen) : l->removed;
        if (rlen > 0 && nr == NULL) {
            *fail = true;
            return false;
        }
        l->removed = nr;
        char *ni = realloc(l->inserted, l->ilen + ilen);
        if (ni == NULL) {
            *fail = true;
            return false;
        }
        memcpy(ni + l->ilen, inserted, ilen);
        l->inserted = ni;
        l->ilen += ilen;
        if (rlen > 0) {
            memcpy(nr + l->rlen, removed, rlen);
            l->rlen += rlen;
        }
        u->bytes += ilen + rlen;
        return true;
    }
    if (kind == UI_UNDO_TYPE) {
        if (rlen != 0 || pos != l->pos + l->ilen)
            return false;
        if (blank(inserted[0]) && l->ilen > 0 && !blank(l->inserted[l->ilen - 1]))
            return false;
        char *n = realloc(l->inserted, l->ilen + ilen);
        if (n == NULL) {
            *fail = true;
            return false;
        }
        memcpy(n + l->ilen, inserted, ilen);
        l->inserted = n;
        l->ilen += ilen;
        u->bytes += ilen;
        return true;
    }
    // UI_UNDO_DELETE: l is a pure deletion at l->pos.
    if (ilen != 0 || l->ilen != 0)
        return false;
    bool before = pos + rlen == l->pos;   // Backspace
    if (!before && pos != l->pos)         // Delete
        return false;
    char *n = malloc(l->rlen + rlen);
    if (n == NULL) {
        *fail = true;
        return false;
    }
    if (before) {
        memcpy(n, removed, rlen);
        memcpy(n + rlen, l->removed, l->rlen);
        l->pos = pos;
    } else {
        memcpy(n, l->removed, l->rlen);
        memcpy(n + l->rlen, removed, rlen);
    }
    free(l->removed);
    l->removed = n;
    l->rlen += rlen;
    u->bytes += rlen;
    return true;
}

int ui__undo_record(ui_undo *u, int kind, size_t pos, const char *removed, size_t rlen,
                    const char *inserted, size_t ilen, size_t cur, size_t anchor)
{
    bool fail = false;
    drop_redo(u);
    if (merge(u, kind, pos, removed, rlen, inserted, ilen, &fail)) {
        trim(u);
        return 0;
    }
    if (!fail && u->n == u->cap) {
        int cap = u->cap == 0 ? 16 : u->cap * 2;
        ui_undo_step *n = realloc(u->steps, (size_t)cap * sizeof *n);
        if (n == NULL)
            fail = true;
        else {
            u->steps = n;
            u->cap = cap;
        }
    }
    ui_undo_step s = { .pos = pos, .rlen = rlen, .ilen = ilen, .cur = cur, .anchor = anchor,
                       .kind = kind };
    if (!fail) {
        s.removed = dup_n(removed, rlen, &fail);
        s.inserted = dup_n(inserted, ilen, &fail);
    }
    if (fail) {
        free_step(&s);
        ui__undo_clear(u);
        return ENOMEM;
    }
    u->steps[u->n++] = s;
    u->done = u->n;
    u->bytes += rlen + ilen;
    u->open = true;
    trim(u);
    return 0;
}

void ui__undo_seal(ui_undo *u)
{
    u->open = false;
}

bool ui__undo_can_undo(const ui_undo *u)
{
    return u->done > 0;
}

bool ui__undo_can_redo(const ui_undo *u)
{
    return u->done < u->n;
}

const ui_undo_step *ui__undo_back(const ui_undo *u)
{
    return u->done > 0 ? &u->steps[u->done - 1] : NULL;
}

void ui__undo_taken(ui_undo *u)
{
    u->done--;
    u->open = false;
}

const ui_undo_step *ui__undo_forward(const ui_undo *u)
{
    return u->done < u->n ? &u->steps[u->done] : NULL;
}

void ui__undo_applied(ui_undo *u)
{
    u->done++;
    u->open = false;
}

void ui__undo_clear(ui_undo *u)
{
    u->done = 0;
    while (u->n > 0)
        free_step(&u->steps[--u->n]);
    u->bytes = 0;
    u->open = false;
}

void ui__undo_free(ui_undo *u)
{
    ui__undo_clear(u);
    free(u->steps);
    u->steps = NULL;
    u->cap = 0;
}
