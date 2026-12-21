#include "settings_widgets.h"
#include "settings_text.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void sw_number_items(ui_widget *dd, int max)
{
    ui_list_clear(dd);
    for (int i = 0; i <= max; i++) {
        char s[12];
        snprintf(s, sizeof s, "%d", i);
        ui_list_add(dd, s, i);
    }
}

ui_widget *sw_number_dropdown(ui_widget *parent, int x, int y, int w, int max)
{
    ui_widget *dd = ui_dropdown_new(parent, x, y, w, 0);
    if (dd != NULL)
        sw_number_items(dd, max);
    return dd;
}

void sw_dropdown_value(ui_widget *dd, char *buf, size_t size)
{
    int sel = ui_list_selected(dd);
    const char *t = sel >= 0 ? ui_list_text(dd, sel) : NULL;
    snprintf(buf, size, "%s", t != NULL ? t : "");
}

void sw_dropdown_select(ui_widget *dd, const char *value)
{
    int n = ui_list_count(dd);
    for (int i = 0; i < n; i++) {
        if (strcmp(ui_list_text(dd, i), value) == 0) {
            ui_list_select(dd, i, true);
            return;
        }
    }
    ui_list_select_none(dd);
}

// ---- Colors in the model's strings ------------------------------------------------------------

int sw_color_of(const char *s)
{
    if (s == NULL || s[0] == '\0')
        return -2;
    return strcmp(s, "none") == 0 ? -1 : atoi(s);
}

void sw_color_string(int color, char *buf, size_t size)
{
    if (color == -1)
        snprintf(buf, size, "none");
    else if (color >= 0)
        snprintf(buf, size, "%d", color);
    else
        snprintf(buf, size, "%s", "");
}

// ---- Preview ----------------------------------------------------------------------------------

typedef struct {
    int bg, fg;
    int pattern;   // 0 none, 1 dots, 2 checker, -1 nothing
} preview;

static int preview_proc(ui_widget *w, int msg, void *arg)
{
    preview *p = ui_widget_data(w);
    if (msg == UI_MSG_CREATE) {
        p->pattern = -1;
        return 1;
    }
    if (msg == UI_MSG_PAINT) {
        int x, y, cw, ch;
        ui_widget_rect(w, &x, &y, &cw, &ch);
        ui_draw_rect(w, 0, 0, cw, ch, ui_color(UI_COLOR_EDGE), false);
        if (p->pattern < 0 || p->bg < 0)
            return 1;
        int iw = cw - 2, ih = ch - 2;
        ui_draw_rect(w, 1, 1, iw, ih, p->bg, true);
        if (p->pattern == 1) {            // one pixel every 4, rows offset (wm_windows.c)
            for (int py = 0; py < ih; py += 4)
                for (int px = (py / 4 % 2) * 2; px < iw; px += 4)
                    ui_draw_rect(w, 1 + px, 1 + py, 1, 1, p->fg, true);
        } else if (p->pattern == 2) {     // every other pixel: the diagonals x - y even
            ui_draw_clip(w, 1, 1, iw, ih);
            for (int k = -ih; k < iw; k += 2)
                ui_draw_line(w, 1 + k, 1, 1 + k + ih, 1 + ih, p->fg);
        }
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

ui_widget *sw_preview_new(ui_widget *parent, int x, int y, int w, int h)
{
    return ui_widget_new(parent, preview_proc, x, y, w, h, sizeof(preview));
}

void sw_preview_set(ui_widget *w, const char *color, const char *pattern, const char *pattern_color)
{
    preview *p = ui_widget_data(w);
    p->bg = color == NULL ? -1 : sw_color_of(color);
    p->fg = sw_color_of(pattern_color);
    p->pattern = pattern == NULL ? -1 : strcmp(pattern, "dots") == 0 ? 1
                 : strcmp(pattern, "checker") == 0 ? 2 : 0;
    if (p->fg < 0 && p->pattern > 0)
        p->pattern = 0;
    ui_widget_invalidate(w);
}

// ---- Stacked bar ------------------------------------------------------------------------------

#define LEGEND_MAX 6
#define BAR_H 12

typedef struct {
    char title[80];
    ace_mem_part_t parts[ACE_MEM_PARTS_MAX];
    int colors[ACE_MEM_PARTS_MAX];
    int n;
    size_t scale;
} stackbar;

static void paint_bar(ui_widget *w, const stackbar *s, int x, int y, int width)
{
    int edge = ui_color(UI_COLOR_EDGE);
    ui_draw_rect(w, x, y, width, BAR_H, edge, false);
    int ix = x + 1, iw = width - 2, iy = y + 1, ih = BAR_H - 2;
    ui_draw_rect(w, ix, iy, iw, ih, 0, true);   // black: free space, and the bar's ground
    size_t run = 0;
    for (int i = 0; i < s->n && s->scale > 0; i++) {
        // By running total, so the rounding never leaves a gap or an overshoot.
        int x0 = ix + (int)((unsigned long long)run * iw / s->scale);
        run += s->parts[i].bytes;
        if (run > s->scale)
            run = s->scale;
        int x1 = ix + (int)((unsigned long long)run * iw / s->scale);
        if (x1 <= x0 || s->colors[i] == STX_MEM_FREE)
            continue;
        if (s->colors[i] == STX_MEM_FRAGMENTED) {
            for (int py = 0; py < ih; py += 2)
                for (int px = x0; px < x1; px += 2)
                    ui_draw_rect(w, px, iy + py, 1, 1, 15, true);   // white dots on black
        } else {
            ui_draw_rect(w, x0, iy, x1 - x0, ih, s->colors[i], true);
        }
    }
}

static void paint_legend(ui_widget *w, const stackbar *s, int x, int y, int width, int pitch)
{
    int text = ui_color(UI_COLOR_TEXT), edge = ui_color(UI_COLOR_EDGE);
    int face = ui_color(UI_COLOR_FACE);
    int col_w = width / 2;
    for (int i = 0; i < LEGEND_MAX; i++) {
        int cx = x + (i / 3) * col_w, cy = y + (i % 3) * pitch;
        // Erase the cell first, also the ones past n: rows of parts that went away.
        ui_draw_rect(w, cx, cy, col_w, pitch, face, true);
        if (i >= s->n)
            continue;
        int sy = cy + (pitch - 7) / 2;
        ui_draw_rect(w, cx, sy, 7, 7, edge, false);
        if (s->colors[i] >= 0) {
            ui_draw_rect(w, cx + 1, sy + 1, 5, 5, s->colors[i], true);
        } else if (s->colors[i] == STX_MEM_FRAGMENTED) {
            ui_draw_rect(w, cx + 1, sy + 1, 5, 5, 0, true);
            for (int d = 0; d < 5; d += 2)
                for (int e = 0; e < 5; e += 2)
                    ui_draw_rect(w, cx + 1 + d, sy + 1 + e, 1, 1, 15, true);
        } else {
            ui_draw_rect(w, cx + 1, sy + 1, 5, 5, 0, true);
        }
        char size[16];
        stx_mem_kb(s->parts[i].bytes, size, sizeof size);
        int right = cx + col_w - 8;
        ui_draw_text(w, cx + 11, cy, s->parts[i].name, text, -1);
        ui_draw_text(w, right - ui_text_width(w, size), cy, size, text, -1);
    }
}

static int stackbar_proc(ui_widget *w, int msg, void *arg)
{
    stackbar *s = ui_widget_data(w);
    if (msg == UI_MSG_CREATE)
        return 1;
    if (msg == UI_MSG_PAINT) {
        int x, y, cw, ch;
        ui_widget_rect(w, &x, &y, &cw, &ch);
        int fh = ui_font_height(w);
        int bar_y = fh + 2;
        ui_draw_rect(w, 0, 0, cw, bar_y, ui_color(UI_COLOR_FACE), true);   // erase the old title
        ui_draw_text(w, 0, 0, s->title, ui_color(UI_COLOR_TEXT), -1);
        paint_bar(w, s, 0, bar_y, cw);
        int legend_y = bar_y + BAR_H + 2;
        int pitch = (ch - legend_y) / 3;
        if (pitch < 10)
            pitch = 10;
        paint_legend(w, s, 0, legend_y, cw, pitch);
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

ui_widget *sw_stackbar_new(ui_widget *parent, int x, int y, int w, int h)
{
    return ui_widget_new(parent, stackbar_proc, x, y, w, h, sizeof(stackbar));
}

void sw_stackbar_set(ui_widget *bar, const char *title, const ace_mem_part_t *parts,
                     const int *colors, int n, size_t scale)
{
    stackbar *s = ui_widget_data(bar);
    if (n > ACE_MEM_PARTS_MAX)
        n = ACE_MEM_PARTS_MAX;
    // Build the new state with zeros past n, so the whole struct compares with memcmp.
    stackbar next;
    memset(&next, 0, sizeof next);
    snprintf(next.title, sizeof next.title, "%s", title);
    if (n > 0) {
        memcpy(next.parts, parts, n * sizeof parts[0]);
        memcpy(next.colors, colors, n * sizeof colors[0]);
    }
    next.n = n;
    next.scale = scale;
    if (memcmp(s, &next, sizeof next) == 0)
        return;     // same content: no repaint (the 2 s refresh would flicker for nothing)
    memcpy(s, &next, sizeof *s);   // not a struct copy: keeps the padding zero
    ui_widget_invalidate(bar);
}
