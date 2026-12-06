#include "sh_edit.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sh_complete.h"

#define KEY_CTRL_A 0x01
#define KEY_CTRL_C 0x03
#define KEY_CTRL_D 0x04
#define KEY_CTRL_E 0x05
#define KEY_BELL   0x07
#define KEY_BS     0x08
#define KEY_TAB    0x09
#define KEY_CTRL_K 0x0b
#define KEY_CTRL_L 0x0c
#define KEY_ENTER  0x0d
#define KEY_CTRL_U 0x15
#define KEY_ESC    0x1b
#define KEY_DEL    0x7f

#define SCREEN_COLUMNS 80   // for the list of matches; the TTY has no size yet

static void put(sh_edit_t *ed, const char *text)
{
    ed->out(ed->ctx, text, strlen(text));
}

static bool is_continuation(char c)
{
    return ((unsigned char)c & 0xc0) == 0x80;   // the 10xxxxxx tail bytes of UTF-8
}

// Characters (not bytes) in line[from..to).
static size_t chars_between(const sh_edit_t *ed, size_t from, size_t to)
{
    size_t n = 0;
    for (size_t i = from; i < to; i++)
        if (!is_continuation(ed->line[i]))
            n++;
    return n;
}

static size_t prev_char(const sh_edit_t *ed, size_t pos)
{
    do
        pos--;
    while (pos > 0 && is_continuation(ed->line[pos]));
    return pos;
}

static size_t next_char(const sh_edit_t *ed, size_t pos)
{
    do
        pos++;
    while (pos < ed->len && is_continuation(ed->line[pos]));
    return pos;
}

// Move the terminal's cursor left by n characters.
static void cursor_left(sh_edit_t *ed, size_t n)
{
    char seq[32];
    if (n > 0) {
        snprintf(seq, sizeof seq, "\033[%zuD", n);
        put(ed, seq);
    }
}

// Draw the prompt and the line, with the cursor where it belongs. Lines
// that wrap past the screen's edge are not handled (the TTY has no size).
static void redraw(sh_edit_t *ed)
{
    put(ed, "\r");
    put(ed, ed->prompt);
    ed->out(ed->ctx, ed->line, ed->len);
    put(ed, "\033[K");
    cursor_left(ed, chars_between(ed, ed->cursor, ed->len));
}

static bool insert(sh_edit_t *ed, const char *text, size_t n)
{
    if (ed->len + n >= sizeof ed->line)
        return false;
    memmove(ed->line + ed->cursor + n, ed->line + ed->cursor, ed->len - ed->cursor);
    memcpy(ed->line + ed->cursor, text, n);
    ed->len += n;
    ed->cursor += n;
    ed->line[ed->len] = '\0';
    return true;
}

static void erase(sh_edit_t *ed, size_t from, size_t to)
{
    memmove(ed->line + from, ed->line + to, ed->len - to);
    ed->len -= to - from;
    ed->line[ed->len] = '\0';
    ed->cursor = from;
}

static void set_line(sh_edit_t *ed, const char *text)
{
    ed->len = strlen(text);
    memcpy(ed->line, text, ed->len + 1);
    ed->cursor = ed->len;
}

// --- History ----------------------------------------------------------------

static const char *history_at(const sh_edit_t *ed, size_t k)
{
    return ed->history[(ed->newest + SH_HISTORY - (k - 1)) % SH_HISTORY];
}

static void history_add(sh_edit_t *ed)
{
    if (ed->len == 0 || (ed->history_count > 0 && strcmp(history_at(ed, 1), ed->line) == 0))
        return;
    char *copy = strdup(ed->line);
    if (copy == NULL)
        return;   // history is a convenience; losing a line is fine
    size_t slot = ed->history_count == 0 ? 0 : (ed->newest + 1) % SH_HISTORY;
    free(ed->history[slot]);
    ed->history[slot] = copy;
    ed->newest = slot;
    if (ed->history_count < SH_HISTORY)
        ed->history_count++;
}

static void browse(sh_edit_t *ed, int step)
{
    if (step > 0 && ed->browse == ed->history_count)
        return;
    if (step < 0 && ed->browse == 0)
        return;
    if (ed->browse == 0)
        memcpy(ed->draft, ed->line, ed->len + 1);
    ed->browse = (size_t)((int)ed->browse + step);
    set_line(ed, ed->browse == 0 ? ed->draft : history_at(ed, ed->browse));
    redraw(ed);
}

// --- Tab --------------------------------------------------------------------

// What to show for a match: its last path component, '/' of a directory included.
static const char *shown_name(const char *match)
{
    size_t len = strlen(match);
    for (size_t i = len > 1 ? len - 1 : 0; i > 0; i--)   // a final '/' belongs to the name
        if (match[i - 1] == '/')
            return match + i;
    return match;
}

static void list_matches(sh_edit_t *ed, const sh_matches_t *m)
{
    size_t widest = 0;
    for (int i = 0; i < m->count; i++)
        if (strlen(shown_name(m->item[i])) > widest)
            widest = strlen(shown_name(m->item[i]));
    size_t cell = widest + 2;
    size_t per_row = SCREEN_COLUMNS / cell;
    if (per_row == 0)
        per_row = 1;
    put(ed, "\n");
    for (int i = 0; i < m->count; i++) {
        const char *name = shown_name(m->item[i]);
        ed->out(ed->ctx, name, strlen(name));
        bool row_end = (size_t)(i + 1) % per_row == 0 || i + 1 == m->count;
        if (row_end) {
            put(ed, "\n");
        } else {
            for (size_t pad = strlen(name); pad < cell; pad++)
                put(ed, " ");
        }
    }
    if (m->more)
        put(ed, "...\n");
}

static void complete(sh_edit_t *ed)
{
    static sh_matches_t m;   // large: not on the stack
    sh_complete(ed->line, ed->cursor, &m);
    if (m.count == 0) {
        put(ed, "\a");
        return;
    }
    size_t wlen = ed->cursor - m.word_start;

    // The longest prefix all matches share.
    size_t common = strlen(m.item[0]);
    for (int i = 1; i < m.count; i++) {
        size_t k = 0;
        while (k < common && m.item[i][k] == m.item[0][k])
            k++;
        common = k;
    }
    while (common > 0 && is_continuation(m.item[0][common]))
        common--;   // never stop inside a UTF-8 character

    if (common > wlen || m.count == 1) {
        char add[SH_LINE_MAX];
        memcpy(add, m.item[0] + wlen, common - wlen);
        size_t n = common - wlen;
        if (m.count == 1 && !m.more && m.item[0][common - 1] != '/')
            add[n++] = ' ';   // a finished word; a directory stays open
        if (insert(ed, add, n))
            redraw(ed);
        else
            put(ed, "\a");
        return;
    }
    if (!ed->tab_again) {
        ed->tab_again = true;   // the first Tab only rings; the second lists
        put(ed, "\a");
        return;
    }
    list_matches(ed, &m);
    redraw(ed);
}

// --- Keys -------------------------------------------------------------------

static void csi_key(sh_edit_t *ed, char final)
{
    const char *params = ed->csi;
    switch (final) {
    case 'A': browse(ed, +1); break;
    case 'B': browse(ed, -1); break;
    case 'C':
        if (ed->cursor < ed->len) {
            size_t to = next_char(ed, ed->cursor);
            ed->out(ed->ctx, "\033[C", 3);
            ed->cursor = to;
        }
        break;
    case 'D':
        if (ed->cursor > 0) {
            ed->cursor = prev_char(ed, ed->cursor);
            cursor_left(ed, 1);
        }
        break;
    case 'H': ed->cursor = 0; redraw(ed); break;
    case 'F': ed->cursor = ed->len; redraw(ed); break;
    case '~':
        if (strcmp(params, "1") == 0 || strcmp(params, "7") == 0) {
            ed->cursor = 0;
            redraw(ed);
        } else if (strcmp(params, "4") == 0 || strcmp(params, "8") == 0) {
            ed->cursor = ed->len;
            redraw(ed);
        } else if (strcmp(params, "3") == 0 && ed->cursor < ed->len) {
            erase(ed, ed->cursor, next_char(ed, ed->cursor));
            redraw(ed);
        }
        break;
    default:
        break;   // unknown key: ignored
    }
}

void sh_edit_init(sh_edit_t *ed, void (*out)(void *ctx, const char *text, size_t len), void *ctx)
{
    memset(ed, 0, sizeof *ed);
    ed->out = out;
    ed->ctx = ctx;
    ed->prompt = "";
}

void sh_edit_begin(sh_edit_t *ed, const char *prompt)
{
    ed->prompt = prompt;
    ed->len = ed->cursor = 0;
    ed->line[0] = '\0';
    ed->browse = 0;
    ed->escape = ESC_NONE;
    ed->tab_again = false;
    redraw(ed);
}

sh_edit_result_t sh_edit_key(sh_edit_t *ed, unsigned char c)
{
    bool was_tab = c == KEY_TAB;
    if (!was_tab && ed->escape == ESC_NONE)
        ed->tab_again = false;

    if (ed->escape == ESC_START) {
        if (c == '[' || c == 'O') {
            ed->escape = ESC_CSI;
            ed->csi_len = 0;
            ed->csi[0] = '\0';
        } else {
            ed->escape = ESC_NONE;   // Esc and a key: not supported, dropped
        }
        return EDIT_MORE;
    }
    if (ed->escape == ESC_CSI) {
        if (c >= 0x40 && c <= 0x7e) {   // the final byte
            ed->escape = ESC_NONE;
            csi_key(ed, (char)c);
        } else if (ed->csi_len + 1 < sizeof ed->csi) {
            ed->csi[ed->csi_len++] = (char)c;
            ed->csi[ed->csi_len] = '\0';
        }
        return EDIT_MORE;
    }

    switch (c) {
    case KEY_ENTER:
    case '\n':
        put(ed, "\n");
        history_add(ed);
        return EDIT_LINE;
    case KEY_CTRL_C:
        put(ed, "^C\n");
        sh_edit_begin(ed, ed->prompt);
        return EDIT_MORE;
    case KEY_CTRL_D:
        if (ed->len == 0)
            return EDIT_EOF;
        if (ed->cursor < ed->len) {
            erase(ed, ed->cursor, next_char(ed, ed->cursor));
            redraw(ed);
        }
        return EDIT_MORE;
    case KEY_CTRL_A:
        ed->cursor = 0;
        redraw(ed);
        return EDIT_MORE;
    case KEY_CTRL_E:
        ed->cursor = ed->len;
        redraw(ed);
        return EDIT_MORE;
    case KEY_CTRL_K:
        ed->len = ed->cursor;
        ed->line[ed->len] = '\0';
        redraw(ed);
        return EDIT_MORE;
    case KEY_CTRL_U:
        erase(ed, 0, ed->cursor);
        redraw(ed);
        return EDIT_MORE;
    case KEY_CTRL_L:
        put(ed, "\033[H\033[2J");   // home, clear screen; the prompt goes to the top
        redraw(ed);
        return EDIT_MORE;
    case KEY_BS:
    case KEY_DEL:
        if (ed->cursor > 0) {
            erase(ed, prev_char(ed, ed->cursor), ed->cursor);
            redraw(ed);
        }
        return EDIT_MORE;
    case KEY_TAB:
        complete(ed);
        return EDIT_MORE;
    case KEY_ESC:
        ed->escape = ESC_START;
        return EDIT_MORE;
    default:
        break;
    }
    if (c < 0x20)
        return EDIT_MORE;   // other control keys do nothing
    char ch = (char)c;
    if (!insert(ed, &ch, 1)) {
        put(ed, "\a");
        return EDIT_MORE;
    }
    if (ed->cursor == ed->len)
        ed->out(ed->ctx, &ch, 1);   // typing at the end: echo (UTF-8 bytes as they come)
    else
        redraw(ed);
    return EDIT_MORE;
}
