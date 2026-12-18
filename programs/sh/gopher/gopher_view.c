// gopher: drawing and moving through a page.
#include "gopher_view.h"

#include <stdio.h>
#include <string.h>

#include "gopher_term.h"
#include "gopher_text.h"

#define LABEL_COLOR "\033[36m"
#define ERROR_COLOR "\033[31m"

static void layout(int *height, int *cols)
{
    int rows;
    term_size(&rows, cols);
    *height = rows - 2;
}

// --- text: rows are pieces of lines, wrapped at the screen width

// Move p one row down; 0 if it is the last row.
static int row_next(const gopher_page_t *pg, gopher_pos_t *p, int cols)
{
    if (pg->n == 0)   // an empty text page has no rows (and no lines array)
        return 0;
    const char *line = gopher_text(pg, p->line);
    size_t next = gopher_wrap_next(line, p->off, cols);
    if (next < strlen(line)) {
        p->off = next;
        return 1;
    }
    if (p->line + 1 >= pg->n)
        return 0;
    p->line++;
    p->off = 0;
    return 1;
}

static int row_prev(const gopher_page_t *pg, gopher_pos_t *p, int cols)
{
    if (pg->n == 0)
        return 0;
    if (p->off > 0) {
        const char *line = gopher_text(pg, p->line);
        size_t o = 0, next;
        while ((next = gopher_wrap_next(line, o, cols)) < p->off)
            o = next;
        p->off = o;
        return 1;
    }
    if (p->line == 0)
        return 0;
    p->line--;
    const char *line = gopher_text(pg, p->line);
    size_t o = 0, next;
    while ((next = gopher_wrap_next(line, o, cols)) < strlen(line))
        o = next;
    p->off = o;
    return 1;
}

// After a resize or a reload the top may point past what exists.
static void text_clamp(const gopher_view_t *v, gopher_pos_t *p)
{
    if (v->page->n == 0) {
        *p = (gopher_pos_t){ 0, 0 };
    } else if (p->line >= v->page->n) {
        p->line = v->page->n - 1;
        p->off = 0;
    } else if (p->off > strlen(gopher_text(v->page, p->line))) {
        p->off = 0;
    }
}

static void text_scroll(gopher_view_t *v, int n, int h, int cols)
{
    text_clamp(v, &v->pos);
    for (; n > 0; n--) {
        gopher_pos_t bottom = v->pos;
        int room = 1;
        for (int i = 0; i < h && room; i++)
            room = row_next(v->page, &bottom, cols);
        if (!room || !row_next(v->page, &v->pos, cols))
            break;
    }
    for (; n < 0; n++)
        if (!row_prev(v->page, &v->pos, cols))
            break;
}

static void text_end(gopher_view_t *v, int h, int cols)
{
    v->pos = (gopher_pos_t){ v->page->n > 0 ? v->page->n - 1 : 0, 0 };
    if (v->page->n == 0)
        return;
    gopher_pos_t p = v->pos;
    while (row_next(v->page, &p, cols))
        ;
    v->pos = p;
    for (int i = 1; i < h; i++)
        if (!row_prev(v->page, &v->pos, cols))
            break;
}

// --- menu: a line is a row

static int find_selectable(const gopher_page_t *pg, int from, int dir)
{
    for (int i = from; i >= 0 && i < pg->n; i += dir)
        if (gopher_selectable(pg, i))
            return i;
    return -1;
}

static void menu_show(gopher_view_t *v, int h)
{
    int *top = &v->pos.line;
    if (v->sel >= 0) {
        if (v->sel < *top)
            *top = v->sel;
        if (v->sel >= *top + h)
            *top = v->sel - h + 1;
        // the first item: show the heading above it
        if (find_selectable(v->page, 0, 1) == v->sel && v->sel < h)
            *top = 0;
    }
    if (*top > v->page->n - h)
        *top = v->page->n - h;
    if (*top < 0)
        *top = 0;
}

void view_home(gopher_view_t *v)
{
    v->pos = (gopher_pos_t){ 0, 0 };
    v->sel = v->kind == GOPHER_PARSE_MENU ? find_selectable(v->page, 0, 1) : -1;
}

void view_move(gopher_view_t *v, int n)
{
    int h, cols;
    layout(&h, &cols);
    if (v->kind == GOPHER_PARSE_TEXT) {
        text_scroll(v, n, h, cols);
        return;
    }
    int dir = n < 0 ? -1 : 1;
    int sel = v->sel;
    for (int i = 0; i < (n < 0 ? -n : n); i++) {
        int next = find_selectable(v->page, (sel < 0 ? (dir > 0 ? v->pos.line - 1 : v->pos.line + h) : sel) + dir, dir);
        if (next >= 0)
            sel = next;
        else
            v->pos.line += dir;   // no item further: scroll over the lines left
    }
    v->sel = sel;
    menu_show(v, h);
}

void view_page(gopher_view_t *v, int dir)
{
    int h, cols;
    layout(&h, &cols);
    if (v->kind == GOPHER_PARSE_TEXT) {
        text_scroll(v, dir * (h - 1), h, cols);
        return;
    }
    v->pos.line += dir * (h - 1);
    if (v->pos.line > v->page->n - h)
        v->pos.line = v->page->n - h;
    if (v->pos.line < 0)
        v->pos.line = 0;
    int sel = find_selectable(v->page, v->pos.line, 1);
    if (sel < 0 || sel >= v->pos.line + h)
        sel = find_selectable(v->page, v->pos.line, -1);
    if (sel >= 0)
        v->sel = sel;
}

void view_edge(gopher_view_t *v, int end)
{
    int h, cols;
    layout(&h, &cols);
    if (!end) {
        view_home(v);
    } else if (v->kind == GOPHER_PARSE_TEXT) {
        text_end(v, h, cols);
    } else {
        v->sel = find_selectable(v->page, v->page->n - 1, -1);
        v->pos.line = v->page->n;   // menu_show pulls it back
        menu_show(v, h);
    }
}

int view_find(gopher_view_t *v, const char *needle)
{
    int h, cols;
    layout(&h, &cols);
    int n = v->page->n;
    int start = v->kind == GOPHER_PARSE_MENU && v->sel >= 0 ? v->sel : v->pos.line;
    for (int k = 1; k <= n; k++) {
        int i = (start + k) % n;
        if (!gopher_find(gopher_text(v->page, i), needle))
            continue;
        if (v->kind == GOPHER_PARSE_TEXT) {
            v->pos = (gopher_pos_t){ i, 0 };
        } else {
            if (gopher_selectable(v->page, i))
                v->sel = i;
            if (i < v->pos.line || i >= v->pos.line + h)
                v->pos.line = i - h / 2;
            menu_show(v, h);
        }
        return 1;
    }
    return 0;
}

// --- drawing

static void draw_menu_row(const gopher_page_t *pg, int i, int selected, int cols)
{
    char label[8];
    int type = pg->lines[i].type;
    gopher_type_label((char)type, label);
    const char *text = gopher_text(pg, i);
    int text_cols = cols - 6;
    if (selected)
        fputs("\033[7m", stdout);
    else if (type != 'i')
        fputs(type == '3' ? ERROR_COLOR : LABEL_COLOR, stdout);
    fputs(label, stdout);
    if (type != 'i')
        fputc(' ', stdout);
    if (!selected)
        fputs("\033[0m", stdout);
    printf("%.*s\033[0m", (int)gopher_clip(text, text_cols > 1 ? text_cols : 1), text);
}

void view_draw(const gopher_view_t *v)
{
    int h, cols;
    layout(&h, &cols);
    gopher_view_t copy = *v;
    gopher_pos_t p = v->pos;
    if (v->kind == GOPHER_PARSE_TEXT)
        text_clamp(&copy, &p);
    for (int r = 0; r < h; r++) {
        printf("\033[%d;1H", r + 2);
        if (v->kind == GOPHER_PARSE_MENU) {
            int i = p.line + r;
            if (i < v->page->n)
                draw_menu_row(v->page, i, i == v->sel, cols);
        } else if (v->page->n > 0 && p.line < v->page->n) {
            const char *line = gopher_text(v->page, p.line);
            size_t next = gopher_wrap_next(line, p.off, cols);
            printf("%.*s", (int)(next - p.off), line + p.off);
            if (!row_next(v->page, &p, cols))
                p.line = v->page->n;   // nothing more
        }
        fputs("\033[K", stdout);
    }
    fflush(stdout);
}
