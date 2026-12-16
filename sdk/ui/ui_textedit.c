// What the text field and the text area share (16.26d): the blinking caret, the cell
// width, the printable test, the out-of-memory log and the clipboard text a paste takes.
#include "ui_internal.h"

#include <errno.h>
#include <stdint.h>

int ui__cell_w(ui_widget *w)
{
    int cw = ui_text_width(w, "0");
    return cw > 0 ? cw : 1;
}

bool ui__is_printable(uint32_t ch)
{
    return ch >= 0x20 && ch != 0x7F && !(ch >= 0x80 && ch < 0xA0);
}

void ui__out_of_memory(const char *fn)
{
    ui__fail(fn, ENOMEM, "out of memory");
}

char *ui__edit_paste_text(const ui_edit *e, bool multiline)
{
    size_t a, b;
    ui__edit_range(e, &a, &b);
    size_t room = e->max == 0 ? SIZE_MAX : e->max - (ui__edit_len(e) - (b - a));
    return ui__clip_paste_text(multiline, room);
}

// ---- The blinking caret --------------------------------------------------------------

static void blink_tick(int id, void *user)
{
    (void)id;
    ui__caret *c = user;
    ui_widget *w = c->w;
    if (w->dying)
        return;   // the destroy cancels the timer
    if (!ui_widget_has_focus(w)) {
        ui_timer_cancel(c->timer);
        c->timer = 0;
        ui_widget_invalidate(w);
        return;
    }
    c->on = !c->on;
    if (ui__empty(c->r))
        ui_widget_invalidate(w);
    else
        ui_widget_invalidate_rect(w, c->r.x, c->r.y, c->r.w, c->r.h);
}

void ui__caret_sync(ui_widget *w, ui__caret *c, bool restart)
{
    c->w = w;
    bool want = ui_widget_has_focus(w) && ui_widget_enabled(w);
    if (!want || restart) {
        if (c->timer != 0)
            ui_timer_cancel(c->timer);
        c->timer = 0;
    }
    if (!want)
        return;
    if (restart || c->timer == 0)
        c->on = true;
    if (c->timer == 0) {
        int id = ui_timer(UI_CURSOR_BLINK_MS, true, blink_tick, c);
        c->timer = id > 0 ? id : 0;
    }
}

void ui__caret_stop(ui__caret *c)
{
    if (c->timer != 0)
        ui_timer_cancel(c->timer);
    c->timer = 0;
}
