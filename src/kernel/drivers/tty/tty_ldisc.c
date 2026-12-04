#include "tty_ldisc.h"

#include <string.h>

#define KEY_BACKSPACE  '\b'
#define KEY_DELETE     0x7f   // what most terminals send for Backspace
#define KEY_KILL_LINE  0x15   // Ctrl-U
#define KEY_ESCAPE     0x1b

static const char ERASE[] = "\b \b";   // back up, blank, back up again
static const char BELL[] = "\a";
static const char NEWLINE[] = "\r\n";

static void echo(tty_ldisc_t *ld, const char *text, size_t len)
{
    if (ld->echo)
        ld->ops.echo(ld->ops.ctx, text, len);
}

// The bell is feedback, not echo: it sounds even with echo off.
static void bell(tty_ldisc_t *ld)
{
    ld->ops.echo(ld->ops.ctx, BELL, 1);
}

static void deliver(tty_ldisc_t *ld, const char *bytes, size_t len)
{
    if (!ld->ops.deliver(ld->ops.ctx, bytes, len))
        bell(ld);   // input queue full: the input is lost
}

static void erase_char(tty_ldisc_t *ld)
{
    if (ld->line_len == 0)
        return;
    ld->line_len--;
    echo(ld, ERASE, strlen(ERASE));
}

static void end_line(tty_ldisc_t *ld)
{
    ld->line[ld->line_len++] = '\n';
    echo(ld, NEWLINE, strlen(NEWLINE));
    deliver(ld, ld->line, ld->line_len);
    ld->line_len = 0;
}

static void add_char(tty_ldisc_t *ld, char c)
{
    if (ld->line_len == TTY_LINE_MAX) {
        bell(ld);
        return;
    }
    ld->line[ld->line_len++] = c;
    echo(ld, &c, 1);
}

// Keys like the arrows arrive as escape sequences (ESC [ A). Canonical mode
// has no use for them, so they are dropped whole instead of leaving "[A" in
// the line. Returns true if c was part of a sequence.
static bool skip_escape(tty_ldisc_t *ld, char c)
{
    switch (ld->escape) {
    case ESCAPE_NONE:
        if (c != KEY_ESCAPE)
            return false;
        ld->escape = ESCAPE_START;
        return true;
    case ESCAPE_START:
        // ESC [ and ESC O start a sequence; ESC plus anything else
        // (e.g. Alt+key) is two bytes long.
        ld->escape = (c == '[' || c == 'O') ? ESCAPE_CSI : ESCAPE_NONE;
        return true;
    case ESCAPE_CSI:
        // Parameters are 0x20-0x3F; a byte in 0x40-0x7E ends the sequence.
        if (c >= 0x40 && c <= 0x7e)
            ld->escape = ESCAPE_NONE;
        return true;
    }
    return false;
}

static void canonical_input(tty_ldisc_t *ld, char c)
{
    if (skip_escape(ld, c))
        return;
    if (c == '\r' || c == '\n')
        end_line(ld);
    else if (c == KEY_BACKSPACE || c == KEY_DELETE)
        erase_char(ld);
    else if (c == KEY_KILL_LINE)
        while (ld->line_len > 0)
            erase_char(ld);
    else if (c == '\t' || (c >= 0x20 && c <= 0x7e))
        add_char(ld, c);
    // Other control characters and non-ASCII bytes are ignored for now.
}

void tty_ldisc_init(tty_ldisc_t *ld, const tty_ldisc_ops_t *ops)
{
    memset(ld, 0, sizeof *ld);
    ld->ops = *ops;
    ld->canonical = true;
    ld->echo = true;
    ld->escape = ESCAPE_NONE;
}

void tty_ldisc_set_mode(tty_ldisc_t *ld, bool canonical, bool echo_on)
{
    if (ld->canonical && !canonical && ld->line_len > 0) {
        deliver(ld, ld->line, ld->line_len);
        ld->line_len = 0;
    }
    ld->canonical = canonical;
    ld->echo = echo_on;
    ld->escape = ESCAPE_NONE;
}

void tty_ldisc_input(tty_ldisc_t *ld, char c)
{
    if (ld->canonical) {
        canonical_input(ld, c);
    } else {
        echo(ld, &c, 1);
        deliver(ld, &c, 1);
    }
}
