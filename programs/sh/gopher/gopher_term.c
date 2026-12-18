// gopher: terminal handling.
#include "gopher_term.h"

#include <ace/utf8.h>
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#include "gopher_menu.h"
#include "gopher_text.h"

#define ESC_WAIT_MS 20   // a lone Esc is told from an arrow key by this wait

static struct termios saved_mode;
static int is_open;

int term_open(void)
{
    if (tcgetattr(0, &saved_mode) != 0)
        return -1;
    struct termios t = saved_mode;
    t.c_lflag &= ~(tcflag_t)(ICANON | ECHO | ISIG);
    t.c_iflag &= ~(tcflag_t)ICRNL;
    t.c_cc[VMIN] = 1;
    t.c_cc[VTIME] = 0;
    tcsetattr(0, TCSANOW, &t);
    fputs("\033[?1049h\033[?25l\033[2J", stdout);
    fflush(stdout);
    is_open = 1;
    return 0;
}

void term_close(void)
{
    if (!is_open)
        return;
    fputs("\033[0m\033[?25h\033[?1049l", stdout);
    fflush(stdout);
    tcsetattr(0, TCSANOW, &saved_mode);
    is_open = 0;
}

void term_size(int *rows, int *cols)
{
    struct winsize ws;
    if (ioctl(0, TIOCGWINSZ, &ws) == 0 && ws.ws_row >= 3 && ws.ws_col > 0) {
        *rows = ws.ws_row;
        *cols = ws.ws_col;
    } else {
        *rows = 24;
        *cols = 80;
    }
}

// --- keys

static unsigned char inbuf[32];
static size_t in_len, in_pos;

// The next byte, or -1 after timeout_ms.
static int next_byte(int timeout_ms)
{
    if (in_pos == in_len) {
        struct pollfd p = { .fd = 0, .events = POLLIN };
        int r = poll(&p, 1, timeout_ms);
        if (r <= 0)
            return r < 0 && errno != EINTR ? KEY_EOF : KEY_TIMEOUT;
        ssize_t n = read(0, inbuf, sizeof inbuf);
        if (n == 0)
            return KEY_EOF;
        if (n < 0)
            return errno == EINTR ? KEY_TIMEOUT : KEY_EOF;
        in_len = (size_t)n;
        in_pos = 0;
    }
    return inbuf[in_pos++];
}

// The key a CSI or SS3 sequence ends with ("1~" is Home, "A" is up...).
static int csi_key(int number, int final)
{
    switch (final) {
    case 'A': return KEY_UP;
    case 'B': return KEY_DOWN;
    case 'C': return KEY_RIGHT;
    case 'D': return KEY_LEFT;
    case 'H': return KEY_HOME;
    case 'F': return KEY_END;
    case '~':
        switch (number) {
        case 1: case 7: return KEY_HOME;
        case 4: case 8: return KEY_END;
        case 5: return KEY_PGUP;
        case 6: return KEY_PGDN;
        }
    }
    return KEY_TIMEOUT;   // unknown: ignored
}

int term_key(int timeout_ms)
{
    int c = next_byte(timeout_ms);
    if (c == 8)
        return KEY_BACKSPACE;
    if (c == '\n')
        return KEY_ENTER;
    if (c != 0x1b)
        return c;
    int c2 = next_byte(ESC_WAIT_MS);
    if (c2 == KEY_TIMEOUT)
        return KEY_ESC;
    if (c2 != '[' && c2 != 'O')
        return c2 < 0 ? c2 : KEY_ESC;
    int number = 0, c3;
    while ((c3 = next_byte(ESC_WAIT_MS)) >= 0 && ((c3 >= '0' && c3 <= '9') || c3 == ';'))
        number = c3 == ';' ? 0 : number * 10 + (c3 - '0');
    return c3 < 0 ? KEY_TIMEOUT : csi_key(number, c3);
}

// --- the title and status lines

static int chars_in(const char *s, size_t bytes)
{
    int n = 0;
    for (size_t i = 0; i < bytes; i++)
        n += ((unsigned char)s[i] & 0xC0) != 0x80;
    return n;
}

// Row text, clipped to cols and padded with spaces.
static void put_row(int row, const char *text, int cols, const char *style)
{
    size_t keep = gopher_clip(text, cols);
    printf("\033[%d;1H%s%.*s%*s\033[0m", row, style, (int)keep, text, cols - chars_in(text, keep), "");
}

void term_title(const char *text)
{
    int rows, cols;
    term_size(&rows, &cols);
    // a long URL is cut on the left, with a < to say so
    char shown[512];
    if (gopher_chars(text) > (size_t)cols) {
        snprintf(shown, sizeof shown, "<%s", gopher_tail(text, cols - 1));
        text = shown;
    }
    put_row(1, text, cols, "\033[7m");
    fflush(stdout);
}

void term_status(const char *text)
{
    int rows, cols;
    term_size(&rows, &cols);
    put_row(rows, text, cols, "");
    fflush(stdout);
}

int term_prompt(const char *label, char *buf, size_t size)
{
    char work[512];
    if (size > sizeof work)
        size = sizeof work;
    snprintf(work, size, "%s", buf);
    size_t len = strlen(work);
    int rows, cols;
    term_size(&rows, &cols);
    for (;;) {
        // the end of the text stays in view
        int room = cols - (int)gopher_chars(label) - 1;
        char line[600];
        snprintf(line, sizeof line, "%s%s", label, gopher_tail(work, room > 1 ? room : 1));
        term_status(line);
        printf("\033[%d;%dH\033[?25h", rows, (int)gopher_chars(line) + 1);
        fflush(stdout);
        int k = term_key(-1);
        fputs("\033[?25l", stdout);
        if (k == KEY_ENTER) {
            snprintf(buf, size, "%s", work);
            return 1;
        }
        if (k == KEY_ESC || k == KEY_CTRL_C || k == KEY_EOF)
            return 0;
        if (k == KEY_BACKSPACE) {
            len = ace_utf8_last_start(work, len);
            work[len] = '\0';
        } else if (k >= 0x20 && k < 0x100 && k != 0x7f && len + 1 < size) {
            work[len++] = (char)k;
            work[len] = '\0';
        }
    }
}

int term_confirm(const char *label)
{
    char line[300];
    snprintf(line, sizeof line, "%s (y/n)", label);
    term_status(line);
    int k;
    do {
        k = term_key(-1);
    } while (k != 'y' && k != 'n' && k != 'Y' && k != 'N' && k != KEY_ESC && k != KEY_EOF && k != KEY_CTRL_C);
    return k == 'y' || k == 'Y';
}
