#include "kshell_line.h"

#include <string.h>

#define KEY_BACKSPACE  '\b'
#define KEY_DELETE     0x7f   // what most terminals send for Backspace
#define KEY_KILL_LINE  0x15   // Ctrl-U
#define KEY_ESCAPE     0x1b
#define KEY_INTERRUPT  0x03   // Ctrl-C
#define KEY_UP         'A'    // final byte of ESC [ A
#define KEY_DOWN       'B'

static const char ERASE[] = "\b \b";   // back up, blank, back up again

static void echo(kshell_line_t *ed, const char *text, size_t len)
{
    ed->echo(ed->ctx, text, len);
}

static void bell(kshell_line_t *ed)
{
    echo(ed, "\a", 1);
}

// One character takes one column, whatever its bytes; wide characters
// (CJK, emoji) and combining marks are not handled.
static void erase_last(kshell_line_t *ed)
{
    ed->len = utf8_last_start(ed->line, ed->len);
    ed->line[ed->len] = '\0';
    echo(ed, ERASE, strlen(ERASE));
}

static void erase_all(kshell_line_t *ed)
{
    while (ed->len > 0)
        erase_last(ed);
}

// Replace the line on screen with text.
static void show(kshell_line_t *ed, const char *text)
{
    erase_all(ed);
    ed->len = strlen(text);
    memcpy(ed->line, text, ed->len + 1);
    echo(ed, ed->line, ed->len);
}

static const char *history_entry(const kshell_line_t *ed, size_t k)
{
    return ed->history[(ed->newest + KSHELL_HISTORY - (k - 1)) % KSHELL_HISTORY];
}

static bool is_blank(const char *text)
{
    for (; *text != '\0'; text++)
        if (*text != ' ' && *text != '\t')
            return false;
    return true;
}

// Blank lines and a repeat of the newest entry are not remembered, so Up
// always shows something new.
static void remember(kshell_line_t *ed, const char *text)
{
    if (is_blank(text))
        return;
    if (ed->history_count > 0 && strcmp(history_entry(ed, 1), text) == 0)
        return;
    ed->newest = (ed->newest + 1) % KSHELL_HISTORY;
    strcpy(ed->history[ed->newest], text);
    if (ed->history_count < KSHELL_HISTORY)
        ed->history_count++;
}

static void history_up(kshell_line_t *ed)
{
    if (ed->browse == ed->history_count) {
        bell(ed);   // no older line
        return;
    }
    if (ed->browse == 0)
        memcpy(ed->draft, ed->line, ed->len + 1);
    ed->browse++;
    show(ed, history_entry(ed, ed->browse));
}

static void history_down(kshell_line_t *ed)
{
    if (ed->browse == 0) {
        bell(ed);   // already on the new line
        return;
    }
    ed->browse--;
    show(ed, ed->browse == 0 ? ed->draft : history_entry(ed, ed->browse));
}

// Any edit turns the line on screen into the new line: the history entry
// it came from stays as it was.
static void edited(kshell_line_t *ed)
{
    ed->browse = 0;
}

// Add one whole character (len bytes), or ring if it doesn't fit.
static void add_char(kshell_line_t *ed, const char *bytes, size_t len)
{
    if (ed->len + len > KSHELL_LINE_MAX) {
        bell(ed);
        return;
    }
    memcpy(ed->line + ed->len, bytes, len);
    ed->len += len;
    ed->line[ed->len] = '\0';
    echo(ed, bytes, len);
    edited(ed);
}

static void erase_char(kshell_line_t *ed)
{
    if (ed->len == 0)
        return;
    erase_last(ed);
    edited(ed);
}

// Ctrl-C: the line is dropped, not remembered, and the prompt comes back.
static void cancel_line(kshell_line_t *ed, char *out)
{
    echo(ed, "^C\n", 3);
    out[0] = '\0';
    ed->len = 0;
    ed->line[0] = '\0';
    ed->browse = 0;
}

static void end_line(kshell_line_t *ed, char *out)
{
    echo(ed, "\n", 1);
    memcpy(out, ed->line, ed->len + 1);
    remember(ed, ed->line);
    ed->len = 0;
    ed->line[0] = '\0';
    ed->browse = 0;
}

// Keys like the arrows arrive as escape sequences (ESC [ A). Up and Down
// browse the history; the others are dropped whole instead of leaving
// "[C" in the line. Returns true if c was part of a sequence.
static bool escape_input(kshell_line_t *ed, char c)
{
    switch (ed->escape) {
    case LINE_ESCAPE_NONE:
        if (c != KEY_ESCAPE)
            return false;
        ed->escape = LINE_ESCAPE_START;
        return true;
    case LINE_ESCAPE_START:
        // ESC [ and ESC O start a sequence; ESC plus anything else
        // (e.g. Alt+key) is two bytes long.
        ed->escape = (c == '[' || c == 'O') ? LINE_ESCAPE_CSI : LINE_ESCAPE_NONE;
        return true;
    case LINE_ESCAPE_CSI:
        // Parameters are 0x20-0x3F; a byte in 0x40-0x7E ends the sequence.
        if (c < 0x40 || c > 0x7e)
            return true;
        ed->escape = LINE_ESCAPE_NONE;
        if (c == KEY_UP)
            history_up(ed);
        else if (c == KEY_DOWN)
            history_down(ed);
        return true;
    }
    return false;
}

void kshell_line_init(kshell_line_t *ed, void (*echo_fn)(void *ctx, const char *text, size_t len),
                      void *ctx)
{
    memset(ed, 0, sizeof *ed);
    ed->echo = echo_fn;
    ed->ctx = ctx;
    ed->escape = LINE_ESCAPE_NONE;
    utf8_reset(&ed->utf8);
}

static bool is_text(char c)
{
    unsigned char b = (unsigned char)c;
    return c == '\t' || (b >= 0x20 && b != KEY_DELETE);
}

bool kshell_line_input(kshell_line_t *ed, char c, char *out)
{
    if (escape_input(ed, c))
        return false;
    if (is_text(c)) {
        size_t len = utf8_feed(&ed->utf8, c);
        if (len > 0)
            add_char(ed, ed->utf8.buf, len);
        return false;
    }
    utf8_reset(&ed->utf8);   // a control key cuts a character short
    if (c == KEY_INTERRUPT) {
        cancel_line(ed, out);
        return true;
    }
    if (c == '\r' || c == '\n') {
        end_line(ed, out);
        return true;
    }
    if (c == KEY_BACKSPACE || c == KEY_DELETE) {
        erase_char(ed);
    } else if (c == KEY_KILL_LINE) {
        erase_all(ed);
        edited(ed);
    }
    // Other control characters are ignored, as in the TTY's canonical mode.
    return false;
}
