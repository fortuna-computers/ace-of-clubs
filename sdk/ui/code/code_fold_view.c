// Folding in the code editor widget (9.2.19d): the view's side of
// code_fold.c (the folded set and the line <-> row mapping) and
// code_regions.c (what can fold). Regions are rescanned lazily, when the text
// changed and someone needs them (painting, a key, the API). The cursor never
// stays inside a fold: moves step over it, anything that lands in it opens it.
#include "code_internal.h"

#include <errno.h>
#include <stdlib.h>

#define BOX 9   // as the tree view's [+]/[-]

void code__fold_sync(code_view *v)
{
    // With folding off no region is shown or folded: the scan waits (the regions
    // stay stale) until folding is turned on, instead of running per keystroke.
    if (!v->folding || !code_fold_stale(v->fold))
        return;
    code_range *r = NULL;
    int n = code_fold_scan(v->syn, v->buf, &r);
    if (n < 0) {
        code__out_of_memory();
        n = 0;
    }
    if (code_fold_set_regions(v->fold, r, n) != 0)
        code__out_of_memory();
    free(r);
}

int code__rows(const code_view *v)
{
    return code_fold_rows(v->fold, code_buf_lines(v->buf));
}

int code__row_of(const code_view *v, int line)
{
    return code_fold_row_of(v->fold, line);
}

int code__line_of(const code_view *v, int row)
{
    int n = code_buf_lines(v->buf);
    int l = code_fold_line_of(v->fold, row < 0 ? 0 : row);
    return l >= n ? n - 1 : l;
}

bool code__gutter_on(const code_view *v)
{
    return v->numbers || (v->folding && code_syn_lang(v->syn) != NULL);
}

int code__fold_x(ui_widget *w, const code_view *v)
{
    if (!v->folding || code_syn_lang(v->syn) == NULL)
        return -1;
    return CODE_PAD + (v->numbers ? v->digits * code__cell_w(w) : 0);
}

// ---- Painting ----

void code__paint_fold(ui_widget *w, code_view *v, int line, int y)
{
    int fx = code__fold_x(w, v);
    const code_range *r = fx < 0 ? NULL : code_fold_region_at(v->fold, line);
    if (r == NULL)
        return;
    int x = fx + (CODE_FOLD_W - BOX) / 2, by = y + (ui_font_height(w) - BOX) / 2;
    int fg = ui_color(UI_COLOR_FIELD_TEXT);
    ui_draw_rect(w, x, by, BOX, BOX, ui_color(UI_COLOR_FIELD), true);
    ui_draw_rect(w, x, by, BOX, BOX, ui_color(UI_COLOR_EDGE), false);
    ui_draw_line(w, x + 2, by + BOX / 2, x + BOX - 3, by + BOX / 2, fg);
    if (code_fold_is_folded(v->fold, line))
        ui_draw_line(w, x + BOX / 2, by + 2, x + BOX / 2, by + BOX - 3, fg);
}

void code__paint_fold_marker(ui_widget *w, code_view *v, int line, int y)
{
    if (!code_fold_is_folded(v->fold, line))
        return;
    size_t len;
    code_buf_line(v->buf, line, &len);
    code__draw_run(w, v, " ... ", 0, 5, code__cell_of(v, line, (int)len), y,
                   ui_color(UI_COLOR_TEXT_DISABLED), false);
}

// ---- Changing folds ----

// After the folded set changed: the cursor leaves what is hidden, the bars and
// the whole view follow.
static void refresh(ui_widget *w, code_view *v, code_snap *s)
{
    if (code_fold_hidden(v->fold, v->cur.line)) {
        bool had_sel = code_buf_cmp(v->cur, v->anchor) != 0;
        int l = code_fold_visible(v->fold, v->cur.line);
        size_t len;
        code_buf_line(v->buf, l, &len);
        v->cur = (ui_code_pos){ l, v->cur.col < (int)len ? v->cur.col : (int)len };
        if (!had_sel)
            v->anchor = v->cur;
    }
    v->goal = -1;
    code__finish(w, v, s);
    ui_widget_invalidate(w);
}

bool code__fold_reveal(code_view *v)
{
    return code_fold_open_line(v->fold, v->cur.line) > 0;
}

bool code__fold_cursor(ui_widget *w, code_view *v, bool fold)
{
    if (!v->folding)
        return false;
    code__fold_sync(v);
    const code_range *r = code_fold_region_around(v->fold, v->cur.line, !fold);
    if (r == NULL)
        return false;
    code_snap s;
    code__snap(v, &s);
    if (code_fold_set(v->fold, r->start, fold) != 0)
        return false;
    refresh(w, v, &s);
    if (code_buf_cmp(s.cur, v->cur) != 0)
        ui_emit(w, UI_CODE_CURSOR, NULL);
    return true;
}

bool code__fold_toggle(ui_widget *w, code_view *v, int line)
{
    if (!v->folding)
        return false;
    code__fold_sync(v);
    if (code_fold_region_at(v->fold, line) == NULL)
        return false;
    code_snap s;
    code__snap(v, &s);
    if (code_fold_set(v->fold, line, !code_fold_is_folded(v->fold, line)) != 0)
        return false;
    refresh(w, v, &s);
    if (code_buf_cmp(s.cur, v->cur) != 0)
        ui_emit(w, UI_CODE_CURSOR, NULL);
    return true;
}

// ---- The API ----

static code_view *view_of(ui_widget *w, const char *fn)
{
    if (!ui__alive(w, fn))
        return NULL;
    if (w->proc != code__proc) {
        ui__fail(fn, EINVAL, "not a code editor");
        return NULL;
    }
    return ui_widget_data(w);
}

int ui_code_fold(ui_widget *w, int line, bool folded)
{
    code_view *v = view_of(w, "ui_code_fold");
    if (v == NULL)
        return -1;
    if (!v->folding)
        return ui__fail("ui_code_fold", ENOTSUP, "folding is off");
    code__fold_sync(v);
    if (code_fold_region_at(v->fold, line) == NULL)
        return ui__fail("ui_code_fold", ENOENT, "no foldable region starts at line %d", line);
    code_snap s;
    code__snap(v, &s);
    if (code_fold_set(v->fold, line, folded) != 0)
        return ui__fail("ui_code_fold", errno, "folding line %d", line);
    refresh(w, v, &s);
    return 0;
}

int ui_code_fold_all(ui_widget *w, bool folded)
{
    code_view *v = view_of(w, "ui_code_fold_all");
    if (v == NULL)
        return -1;
    if (!v->folding)
        return ui__fail("ui_code_fold_all", ENOTSUP, "folding is off");
    code__fold_sync(v);
    code_snap s;
    code__snap(v, &s);
    if (code_fold_all(v->fold, folded) != 0)
        return ui__fail("ui_code_fold_all", ENOMEM, "out of memory");
    refresh(w, v, &s);
    return 0;
}

bool ui_code_folded(ui_widget *w, int line)
{
    code_view *v = view_of(w, "ui_code_folded");
    if (v == NULL)
        return false;
    code__fold_sync(v);
    return code_fold_is_folded(v->fold, line);
}
