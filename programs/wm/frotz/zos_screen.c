// zos_screen: Frotz's output functions (os_*) on the zscreen widget (14.28d).
//
// The lower window is a stream of text: the widget wraps it, so the core's own wraps are
// turned back into spaces (ace_soft_wrap) and its newlines, which reach the front end as
// cursor moves and scrolls, become '\n'. The upper window is a grid at the cursor the core
// sets. Header fields, colors and styles follow the dumb front end's choices.
#include "zos.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "zmap.h"
#include "zui.h"

#define OBUF 1024

static char obuf[OBUF];
static size_t olen;
static zs_pen obuf_pen;         // the pen of what is in obuf
static zs_pen pen = { 0, ZS_DEFAULT, ZS_DEFAULT };
static int fg_color = 1, bg_color = 1;
static int lower_row = -1;      // the row the core last put the lower window's cursor on
static int soft_wrap;           // the next newline is a word wrap: a space, not a line end
static int last_ch;             // the last character sent to the lower window; 0 after input
static int urow, ucol;          // the upper window's cursor, 0-based
static int upper_rows;
static int started;             // os_init_screen has run

static int same_pen(zs_pen a, zs_pen b)
{
    return a.style == b.style && a.fg == b.fg && a.bg == b.bg;
}

void zos_flush(void)
{
    if (olen > 0)
        zui_lower_print(obuf, olen, obuf_pen);
    olen = 0;
}

static void lower_put(const char *s, size_t n)
{
    if (olen > 0 && !same_pen(obuf_pen, pen))
        zos_flush();
    if (olen + n > OBUF)
        zos_flush();
    obuf_pen = pen;
    memcpy(obuf + olen, s, n);
    olen += n;
    if (n > 0)
        last_ch = (unsigned char)s[n - 1];
}

void zos_echo(const char *utf8, size_t n)
{
    zos_flush();
    zui_lower_print(utf8, n, pen);
    last_ch = 0;
}

// A newline in the lower window, or the space a word wrap took away.
static void lower_newline(void)
{
    if (soft_wrap) {
        soft_wrap = 0;
        if (last_ch != ' ' && last_ch != '\n' && last_ch != 0)
            lower_put(" ", 1);
        return;
    }
    lower_put("\n", 1);
}

void ace_soft_wrap(void)
{
    if (cwin == 0)
        soft_wrap = 1;
}

void ace_split_window(int rows)
{
    if (!started)
        return;
    upper_rows = rows;
    zui_upper_rows(rows);
}

// ---- Characters and strings ----------------------------------------------------------------------

static void put_utf8(const char *s, size_t n)
{
    if (cwin == 0) {
        lower_put(s, n);
        return;
    }
    char one[8];
    memcpy(one, s, n);
    one[n] = '\0';
    zui_upper_put(urow, ucol, one, pen);
    ucol++;
}

void os_display_char(zchar c)
{
    char b[5];
    int n;
    if (c == ZC_GAP) {
        put_utf8(" ", 1);
        put_utf8(" ", 1);
    } else if (c == ZC_INDENT) {
        for (int i = 0; i < 3; i++)
            put_utf8(" ", 1);
    } else if ((c >= 32 && c <= 126) || c >= ZC_LATIN1_MIN) {
        n = zt_utf8_encode(c, b);
        put_utf8(b, (size_t)n);
    }
}

int os_get_text_style(void);

static zs_pen make_pen(void)
{
    zs_pen p = { 0, (uint8_t)zm_color(fg_color), (uint8_t)zm_color(bg_color) };
    return p;
}

void os_set_text_style(int x)
{
    pen.style = 0;
    if (x & REVERSE_STYLE)
        pen.style |= ZS_REVERSE;
    if (x & BOLDFACE_STYLE)
        pen.style |= ZS_BOLD;
    if (x & EMPHASIS_STYLE)
        pen.style |= ZS_ITALIC;
    if (x & FIXED_WIDTH_STYLE)
        pen.style |= ZS_FIXED;
}

int os_get_text_style(void)
{
    int x = 0;
    if (pen.style & ZS_REVERSE)
        x |= REVERSE_STYLE;
    if (pen.style & ZS_BOLD)
        x |= BOLDFACE_STYLE;
    if (pen.style & ZS_ITALIC)
        x |= EMPHASIS_STYLE;
    if (pen.style & ZS_FIXED)
        x |= FIXED_WIDTH_STYLE;
    return x;
}

void os_set_colour(int newfg, int newbg)
{
    fg_color = newfg;
    bg_color = newbg;
    zs_pen p = make_pen();
    pen.fg = p.fg;
    pen.bg = p.bg;
}

void os_display_string(const zchar *s)
{
    zchar c;
    if (cwin == 0 && zos_swallow(s))
        return;
    while ((c = *s++) != 0) {
        if (c == ZC_NEW_FONT)
            s++;
        else if (c == ZC_NEW_STYLE)
            os_set_text_style(*s++);
        else
            os_display_char(c);
    }
}

void os_set_font(int x)
{
    (void)x;
}

int os_font_data(int font, int *height, int *width)
{
    if (font == TEXT_FONT) {
        *height = 1;
        *width = 1;
        return 1;
    }
    return 0;
}

int os_char_width(zchar c)
{
    (void)c;
    return 1;
}

int os_string_width(const zchar *s)
{
    int width = 0;
    zchar c;
    while ((c = *s++) != 0) {
        if (c == ZC_NEW_STYLE || c == ZC_NEW_FONT)
            s++;
        else
            width++;
    }
    return width;
}

int os_check_unicode(int font, zchar c)
{
    (void)font;
    return c < 0x100 ? 3 : 0;       // the card's fonts are Latin-1: output (1) and input (2)
}

int os_peek_colour(void)
{
    return 0;
}

int os_from_true_colour(zword colour)
{
    return zm_from_true(colour);
}

zword os_to_true_colour(int index)
{
    return (zword)zm_to_true(index);
}

// ---- Cursor, erase and scroll ----------------------------------------------------------------------

void os_set_cursor(int row, int col)
{
    if (cwin == 0) {
        // The lower window is a stream: moving down is a newline, anything else is ignored.
        if (lower_row >= 0 && row > lower_row)
            for (int i = lower_row; i < row && i < lower_row + 50; i++)
                lower_newline();
        lower_row = row;
        return;
    }
    urow = row > 0 ? row - 1 : 0;
    ucol = col > 0 ? col - 1 : 0;
}

void os_scroll_area(int top, int left, int bottom, int right, int units)
{
    (void)top; (void)left; (void)bottom; (void)right;
    if (cwin == 0)
        for (int i = 0; i < units && i < 50; i++)
            lower_newline();
}

void os_erase_area(int top, int left, int bottom, int right, int win)
{
    zs_pen p = pen;
    p.style = 0;
    if (win == -2 || win == 0 || (win == -1 && cwin == 0 && top > upper_rows)) {
        if (win == -1)
            return;             // part of a line of the stream: it cannot be taken back
        zos_flush();
        zui_lower_clear(p);
        lower_row = -1;
        soft_wrap = 0;
        last_ch = 0;
        if (win == 0)
            return;
        zui_upper_clear(p);
        return;
    }
    // The upper window (or part of it): blank cells.
    int cols;
    zui_size(&(int){ 0 }, &cols);
    if (top <= 1 && left <= 1 && right >= cols && bottom >= upper_rows) {
        zui_upper_clear(p);
        return;
    }
    char *blank = malloc((size_t)(right - left + 2));
    if (blank == NULL)
        return;
    memset(blank, ' ', (size_t)(right - left + 1));
    blank[right - left + 1] = '\0';
    for (int r = top; r <= bottom; r++)
        zui_upper_put(r - 1, left - 1, blank, p);
    free(blank);
}

bool os_repaint_window(int win, int ypos_old, int ypos_new, int xpos, int ysize, int xsize)
{
    (void)win; (void)ypos_old; (void)ypos_new; (void)xpos; (void)ysize; (void)xsize;
    return FALSE;
}

// ---- Header ----------------------------------------------------------------------------------------

static void header_size(void)
{
    int rows, cols;
    zui_size(&rows, &cols);
    if (rows > 255)
        rows = 255;
    if (cols > 255)
        cols = 255;
    z_header.screen_rows = rows;
    z_header.screen_cols = cols;
    z_header.screen_height = rows;
    z_header.screen_width = cols;
    z_header.font_height = 1;
    z_header.font_width = 1;
}

void os_init_screen(void)
{
    if (z_header.version == V6) {
        zos_flush();
        zui_message("Version 6 stories are not supported.", 1);
        zui_close();
        fprintf(stderr, "frotz: %s: version 6 stories are not supported\n", f_setup.story_file);
        exit(1);
    }
    if (z_header.version >= V5 && f_setup.undo_slots == 0)
        z_header.flags &= ~UNDO_FLAG;
    if (z_header.version == V3)
        z_header.config |= CONFIG_SPLITSCREEN;
    if (z_header.version >= V4)
        z_header.config |= CONFIG_BOLDFACE | CONFIG_EMPHASIS | CONFIG_FIXED | CONFIG_TIMEDINPUT;
    if (z_header.version >= V5) {
        z_header.config |= CONFIG_COLOUR;
        z_header.flags &= ~(MOUSE_FLAG | MENU_FLAG);
    }
    header_size();
    z_header.default_foreground = DEFAULT_COLOUR;
    z_header.default_background = DEFAULT_COLOUR;
    z_header.interpreter_number = f_setup.interpreter_number == INTERP_DEFAULT
        ? INTERP_DEC_20 : f_setup.interpreter_number;
    z_header.interpreter_version = 'F';
    started = 1;
    if (z_header.version <= V3) {   // the status line
        upper_rows = 1;
        zui_upper_rows(1);
    }
}

// The window changed size: the header (in the story's memory too) and the core's windows.
void zos_resized(void)
{
    if (!started)
        return;
    header_size();
    SET_BYTE(H_SCREEN_ROWS, z_header.screen_rows);
    SET_BYTE(H_SCREEN_COLS, z_header.screen_cols);
    if (z_header.version >= V5) {
        SET_WORD(H_SCREEN_WIDTH, z_header.screen_width);
        SET_WORD(H_SCREEN_HEIGHT, z_header.screen_height);
    }
    resize_screen();
}

// ---- The rest of the OS layer that has no screen to touch -------------------------------------

void os_reset_screen(void)
{
    zos_flush();
}

void os_more_prompt(void)
{
}

void os_beep(int volume)
{
    (void)volume;
    zui_beep();
}

void os_init_sound(void) {}
void os_prepare_sample(int a) { (void)a; }
void os_finish_with_sample(int a) { (void)a; }
void os_start_sample(int a, int b, int c, zword d) { (void)a; (void)b; (void)c; (void)d; }
void os_stop_sample(int a) { (void)a; }
void os_restart_game(int stage) { (void)stage; }
void os_init_setup(void) {}
zword os_read_mouse(void) { return 0; }

bool os_picture_data(int num, int *height, int *width)
{
    (void)num; (void)height; (void)width;
    return FALSE;
}

void os_draw_picture(int num, int row, int col)
{
    (void)num; (void)row; (void)col;
}
