// The text field's buffer (ui_internal.h, task 9.2.5): a UTF-8 string with
// a cursor, an anchor (the selection lies between them) and a length limit
// in bytes. Pure: no drawing, no widgets, so the host tests need no
// backend. Offsets are bytes and always sit on a code point start.
#include "ui_internal.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

const char *ui__edit_str(const ui_edit *e)
{
    return e->text != NULL ? e->text : "";
}

size_t ui__edit_len(const ui_edit *e)
{
    return strlen(ui__edit_str(e));
}

bool ui__edit_has_selection(const ui_edit *e)
{
    return e->cur != e->anchor;
}

static size_t lo(const ui_edit *e)
{
    return e->cur < e->anchor ? e->cur : e->anchor;
}

static size_t hi(const ui_edit *e)
{
    return e->cur < e->anchor ? e->anchor : e->cur;
}

void ui__edit_range(const ui_edit *e, size_t *start, size_t *end)
{
    *start = lo(e);
    *end = hi(e);
}

size_t ui__edit_snap(const ui_edit *e, size_t i)
{
    const char *s = ui__edit_str(e);
    size_t len = strlen(s);
    if (i >= len)
        return len;
    while (i > 0 && ((unsigned char)s[i] & 0xC0) == 0x80)
        i--;
    return i;
}

// Replace bytes [from, to) with ins (len inslen); the cursor goes after it.
static int splice(ui_edit *e, size_t from, size_t to, const char *ins, size_t inslen)
{
    const char *s = ui__edit_str(e);
    size_t len = strlen(s), newlen = len - (to - from) + inslen;
    if (e->max != 0 && newlen > e->max)
        return ENOSPC;
    char *n = malloc(newlen + 1);
    if (n == NULL)
        return ENOMEM;
    memcpy(n, s, from);
    memcpy(n + from, ins, inslen);
    memcpy(n + from + inslen, s + to, len - to);
    n[newlen] = '\0';
    free(e->text);
    e->text = n;
    e->cur = e->anchor = from + inslen;
    return 0;
}

int ui__edit_set(ui_edit *e, const char *s)
{
    size_t len = strlen(s);
    if (e->max != 0 && len > e->max)
        return EINVAL;
    return splice(e, 0, ui__edit_len(e), s, len);
}

int ui__edit_set_max(ui_edit *e, size_t max)
{
    e->max = max;
    size_t len = ui__edit_len(e);
    if (max == 0 || len <= max)
        return 0;
    const char *s = ui__edit_str(e);
    size_t cut = 0;
    while (cut < len && ui__utf8_next(s, cut) <= max)
        cut = ui__utf8_next(s, cut);
    size_t cur = e->cur < cut ? e->cur : cut, anchor = e->anchor < cut ? e->anchor : cut;
    int err = splice(e, cut, len, "", 0);
    e->cur = cur;
    e->anchor = anchor;
    return err;
}

int ui__edit_insert(ui_edit *e, const char *s)
{
    return splice(e, lo(e), hi(e), s, strlen(s));
}

static bool is_word(unsigned char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'
           || c >= 0x80;
}

size_t ui__edit_word_prev(const ui_edit *e, size_t i)
{
    if (e->one_word)
        return 0;
    const char *s = ui__edit_str(e);
    while (i > 0 && !is_word((unsigned char)s[i - 1]))
        i--;
    while (i > 0 && is_word((unsigned char)s[i - 1]))
        i--;
    return i;
}

size_t ui__edit_word_next(const ui_edit *e, size_t i)
{
    const char *s = ui__edit_str(e);
    size_t len = strlen(s);
    if (e->one_word)
        return len;
    while (i < len && is_word((unsigned char)s[i]))
        i++;
    while (i < len && !is_word((unsigned char)s[i]))
        i++;
    return i;
}

// The class of a byte for a double-click: 0 word, 1 blank, 2 other.
static int char_class(unsigned char c)
{
    if (is_word(c))
        return 0;
    if (c == ' ' || c == '\t')
        return 1;
    return 2;
}

void ui__edit_word_at(const ui_edit *e, size_t i, size_t *from, size_t *to)
{
    const char *s = ui__edit_str(e);
    size_t len = strlen(s);
    if (i > len)
        i = len;
    if (e->one_word) {
        *from = 0;
        *to = len;
        return;
    }
    // A double-click past the end, or on a line break, takes the character
    // before it; a line break itself is never selected.
    if (i == len || s[i] == '\n') {
        if (i == 0 || s[i - 1] == '\n') {
            *from = *to = i;
            return;
        }
        i--;
    }
    int cls = char_class((unsigned char)s[i]);
    size_t a = i, b = i;
    while (a > 0 && s[a - 1] != '\n' && char_class((unsigned char)s[a - 1]) == cls)
        a--;
    while (b < len && s[b] != '\n' && char_class((unsigned char)s[b]) == cls)
        b++;
    *from = a;
    *to = b;
}

int ui__edit_delete(ui_edit *e, int dir, bool word, bool *changed)
{
    const char *s = ui__edit_str(e);
    size_t from = lo(e), to = hi(e);
    if (from == to) {
        if (dir < 0 && from > 0)
            from = word ? ui__edit_word_prev(e, from) : ui__utf8_prev(s, from);
        else if (dir > 0 && to < strlen(s))
            to = word ? ui__edit_word_next(e, to) : ui__utf8_next(s, to);
    }
    *changed = from != to;
    if (!*changed)
        return 0;
    return splice(e, from, to, "", 0);
}

void ui__edit_move(ui_edit *e, size_t to, bool extend)
{
    e->cur = ui__edit_snap(e, to);
    if (!extend)
        e->anchor = e->cur;
}

void ui__edit_select(ui_edit *e, size_t start, size_t end)
{
    e->anchor = ui__edit_snap(e, start);
    e->cur = ui__edit_snap(e, end);
}

int ui__edit_append(ui_edit *e, const char *s)
{
    const char *old = ui__edit_str(e);
    size_t oldlen = strlen(old), addlen = strlen(s), len = oldlen + addlen;
    // Where the kept text starts: the first line start (never the very end)
    // from which what is left fits, else the first code point start that fits.
    size_t from = 0;
    if (e->max != 0 && len > e->max) {
        char *all = malloc(len + 1);
        if (all == NULL)
            return ENOMEM;
        memcpy(all, old, oldlen);
        memcpy(all + oldlen, s, addlen + 1);
        bool found = false;
        for (size_t i = 0; i < len && !found; i++) {
            if ((i == 0 || all[i - 1] == '\n') && len - i <= e->max) {
                from = i;
                found = true;
            }
        }
        for (size_t i = 0; i < len && !found; i = ui__utf8_next(all, i)) {
            if (len - i <= e->max) {
                from = i;
                found = true;
            }
        }
        size_t keep = len - from;
        memmove(all, all + from, keep + 1);
        free(e->text);
        e->text = all;
    } else {
        char *n = realloc(e->text, len + 1);
        if (n == NULL)
            return ENOMEM;
        memcpy(n + oldlen, s, addlen + 1);
        e->text = n;
    }
    e->cur = e->cur > from ? e->cur - from : 0;
    e->anchor = e->anchor > from ? e->anchor - from : 0;
    return 0;
}
