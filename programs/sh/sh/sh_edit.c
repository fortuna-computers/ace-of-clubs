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

#define DEFAULT_COLUMNS 80   // when sh cannot read the terminal's width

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

// --- Screen geometry --------------------------------------------------------
// The prompt and the line fill rows of ed->columns characters (one column per
// UTF-8 character). ed->cursor_row is the row, counted from the prompt's first
// row, that the terminal's cursor is on. The cursor is never left in the
// "pending wrap" state: text ending exactly at a row's end is followed by
// "\r\n", so the cursor really is at column 0 of the next row.

static size_t chars_in(const char *text)
{
    size_t n = 0;
    for (; *text != '\0'; text++)
        if (!is_continuation(*text))
            n++;
    return n;
}

// The screen column (counted from the prompt's start, across rows) of byte pos.
static size_t column_of(const sh_edit_t *ed, size_t pos)
{
    return chars_in(ed->prompt) + chars_between(ed, 0, pos);
}

static void move_vertical(sh_edit_t *ed, size_t from_row, size_t to_row)
{
    char seq[32];
    if (to_row > from_row)
        snprintf(seq, sizeof seq, "\033[%zuB", to_row - from_row);
    else if (to_row < from_row)
        snprintf(seq, sizeof seq, "\033[%zuA", from_row - to_row);
    else
        return;
    put(ed, seq);
}

// Put the terminal's cursor on the screen column col (see column_of).
static void move_to(sh_edit_t *ed, size_t col)
{
    char seq[32];
    size_t row = col / ed->columns;
    move_vertical(ed, ed->cursor_row, row);
    ed->cursor_row = row;
    put(ed, "\r");
    if (col % ed->columns > 0) {
        snprintf(seq, sizeof seq, "\033[%zuC", col % ed->columns);
        put(ed, seq);
    }
}

// Draw the prompt and the line, with the cursor where it belongs.
static void redraw(sh_edit_t *ed)
{
    move_vertical(ed, ed->cursor_row, 0);
    put(ed, "\r\033[J");   // clear from the first row down: the old line may be longer
    put(ed, ed->prompt);
    ed->out(ed->ctx, ed->line, ed->len);
    size_t end = column_of(ed, ed->len);
    if (end > 0 && end % ed->columns == 0)
        put(ed, "\r\n");
    ed->cursor_row = end / ed->columns;
    move_to(ed, column_of(ed, ed->cursor));
}

// Leave the terminal's cursor after the whole line (before output starts).
static void move_to_end(sh_edit_t *ed)
{
    move_to(ed, column_of(ed, ed->len));
}

// Whether the last character in the line has all its UTF-8 bytes.
static bool last_char_complete(const sh_edit_t *ed)
{
    if (ed->len == 0)
        return true;
    size_t start = prev_char(ed, ed->len);
    unsigned char lead = (unsigned char)ed->line[start];
    size_t need = lead >= 0xf0 ? 4 : lead >= 0xe0 ? 3 : lead >= 0xc0 ? 2 : 1;
    return ed->len - start >= need;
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
    size_t per_row = ed->columns / cell;
    if (per_row == 0)
        per_row = 1;
    move_to_end(ed);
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
    ed->cursor_row = 0;   // the list ended with a new line: the prompt starts a fresh row
    redraw(ed);
}

// --- Keys -------------------------------------------------------------------

// The cursor moved: bring the terminal's cursor along.
static void step_to_cursor(sh_edit_t *ed)
{
    move_to(ed, column_of(ed, ed->cursor));
}

static void csi_key(sh_edit_t *ed, char final)
{
    const char *params = ed->csi;
    switch (final) {
    case 'A': browse(ed, +1); break;
    case 'B': browse(ed, -1); break;
    case 'C':
        if (ed->cursor < ed->len) {
            ed->cursor = next_char(ed, ed->cursor);
            step_to_cursor(ed);
        }
        break;
    case 'D':
        if (ed->cursor > 0) {
            ed->cursor = prev_char(ed, ed->cursor);
            step_to_cursor(ed);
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
    ed->columns = DEFAULT_COLUMNS;
}

void sh_edit_set_columns(sh_edit_t *ed, size_t columns)
{
    ed->columns = columns > 0 ? columns : DEFAULT_COLUMNS;
}

void sh_edit_begin(sh_edit_t *ed, const char *prompt)
{
    ed->prompt = prompt;
    ed->len = ed->cursor = 0;
    ed->line[0] = '\0';
    ed->browse = 0;
    ed->escape = ESC_NONE;
    ed->tab_again = false;
    ed->cursor_row = 0;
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
        move_to_end(ed);   // output starts below the whole line
        put(ed, "\n");
        history_add(ed);
        return EDIT_LINE;
    case KEY_CTRL_C:
        move_to_end(ed);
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
        ed->cursor_row = 0;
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
    if (ed->cursor == ed->len) {
        ed->out(ed->ctx, &ch, 1);   // typing at the end: echo (UTF-8 bytes as they come)
        size_t end = column_of(ed, ed->len);
        // A row filled exactly: wrap now (never between the bytes of a character).
        if (end % ed->columns == 0 && last_char_complete(ed)) {
            put(ed, "\r\n");
            ed->cursor_row = end / ed->columns;
        }
    } else
        redraw(ed);
    return EDIT_MORE;
}
