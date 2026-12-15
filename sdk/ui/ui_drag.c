// Drag and drop (task 9.9a, ui.h "Drag and drop"): the gesture and the
// target. A list box arms it on a press over a selected row; the move that
// passes the threshold asks the source (UI_DRAG_BEGIN); from then on every
// move asks the widget under the pointer (UI_DRAG_OVER) and the release
// drops. One drag per process; the payload is the program's.
#include "ui_internal.h"

#include <stdlib.h>

#define THRESHOLD 4       // px from the press, in x or y
#define SCROLL_MS 100     // auto-scroll: one row per step
#define HID_ESC 0x29

typedef enum {
    IDLE,
    ARMED,       // pressed on a selected row, not moved far enough yet
    ACTIVE,      // the program accepted: moves go to the targets
    CANCELLED,   // Esc: ignore the rest of the gesture until the release
} phase;

static struct {
    phase ph;
    ui_widget *source;
    int sx, sy;                 // the press, window coordinates
    ui_widget *target;          // the widget whose last UI_DRAG_OVER ran
    ui_drop_effect effect;      // what it answered
    int x, y;                   // the pointer now, window coordinates
    unsigned mods;
    ui_widget *hover;           // the widget that got UI_MSG_DRAG_HOVER last
    ui_widget *scroll;          // the widget being auto-scrolled
    int dir;                    // ... and which way
    int timer;                  // its timer, -1 none
} d = { .timer = -1 };

static bool has_handler(ui_widget *w, int event)
{
    for (int i = 0; i < w->nhandlers; i++) {
        if (w->handlers[i].event == event)
            return true;
    }
    return false;
}

// The event's argument as seen from w.
static ui_drag drag_for(ui_widget *w, ui_drop_effect effect)
{
    ui_rect r = ui__abs_rect(w);
    return (ui_drag){ .source = d.source, .x = d.x - r.x, .y = d.y - r.y, .mods = d.mods,
                      .effect = effect };
}

static void stop_scroll(void)
{
    if (d.timer >= 0)
        ui_timer_cancel(d.timer);
    d.timer = -1;
    d.scroll = NULL;
    d.dir = 0;
}

// The pointer left the hovered widget (or the drag ended).
static void leave_hover(void)
{
    ui_widget *h = d.hover;
    d.hover = NULL;
    if (h != NULL && !h->dying) {
        ui_drag_hover hv = { .leave = true };
        ui__send(h, UI_MSG_DRAG_HOVER, &hv);
    }
}

static void over(ui_widget *root);

static void scroll_tick(int id, void *user)
{
    (void)id;
    (void)user;
    if (d.ph != ACTIVE || d.scroll == NULL || d.scroll->dying) {
        stop_scroll();
        return;
    }
    ui_widget *root = ui__root(d.source);
    ui_drag_scroll s = { .dir = d.dir, .step = true };
    ui__send(d.scroll, UI_MSG_DRAG_SCROLL, &s);
    over(root);   // the row under the pointer changed
}

// Start, keep or stop the auto-scroll for the widget the pointer is over.
static void update_scroll(ui_widget *t)
{
    int dir = 0;
    if (t != NULL) {
        ui_rect r = ui__abs_rect(t);
        ui_drag_scroll s = { .y = d.y - r.y };
        ui__send(t, UI_MSG_DRAG_SCROLL, &s);
        dir = s.dir;
    }
    if (dir == 0 || t != d.scroll)
        stop_scroll();
    if (dir == 0)
        return;
    d.scroll = t;
    d.dir = dir;
    if (d.timer < 0)
        d.timer = ui_timer(SCROLL_MS, true, scroll_tick, NULL);
}

// UI_DRAG_OVER to the widget under the pointer, or the nearest parent that
// has the callback.
static void over(ui_widget *root)
{
    ui_widget *t = NULL;
    ui_drop_effect eff = UI_DROP_NONE;
    for (ui_widget *w = ui__hit(root, d.x, d.y); w != NULL && !w->dying; w = w->parent) {
        if (!ui_widget_enabled(w) || !has_handler(w, UI_DRAG_OVER))
            continue;
        ui_drag dr = drag_for(w, UI_DROP_NONE);
        ui_emit(w, UI_DRAG_OVER, &dr);
        t = w;
        eff = dr.effect;
        break;
    }
    if (d.ph != ACTIVE)
        return;   // a callback destroyed the source
    d.target = t != NULL && !t->dying ? t : NULL;
    d.effect = d.target != NULL ? eff : UI_DROP_NONE;
    if (d.hover != d.target)
        leave_hover();
    if (d.target != NULL) {
        ui_rect r = ui__abs_rect(d.target);
        ui_drag_hover hv = { .x = d.x - r.x, .y = d.y - r.y };
        d.hover = d.target;
        ui__send(d.target, UI_MSG_DRAG_HOVER, &hv);
        if (d.ph != ACTIVE)
            return;
    }
    update_scroll(d.target);
}

bool ui__drag_arm(ui_widget *w, int x, int y)
{
    if (d.ph == ACTIVE || !has_handler(w, UI_DRAG_BEGIN))
        return false;
    stop_scroll();
    ui_rect r = ui__abs_rect(w);
    d.ph = ARMED;
    d.source = w;
    d.sx = d.x = r.x + x;
    d.sy = d.y = r.y + y;
    d.target = NULL;
    d.effect = UI_DROP_NONE;
    return true;
}

// The move that passes the threshold: ask the source.
static bool begin(void)
{
    ui_widget *src = d.source;
    ui_drag dr = drag_for(src, UI_DROP_NONE);
    ui_emit(src, UI_DRAG_BEGIN, &dr);
    if (d.ph != ARMED)
        return false;   // the callback destroyed the source
    bool ok = dr.accept;
    ui__send(src, UI_MSG_DRAG_BEGUN, &ok);
    if (!ok) {
        d.ph = IDLE;
        return false;
    }
    d.ph = ACTIVE;
    return true;
}

bool ui__drag_motion(ui_widget *root, int x, int y, unsigned mods, unsigned buttons)
{
    if (d.ph == IDLE || ui__root(d.source) != root)
        return false;
    if (!(buttons & (1u << UI_BUTTON_LEFT))) {   // the release got lost: forget the gesture
        ui_widget *src = d.source;
        bool was_active = d.ph == ACTIVE;
        stop_scroll();
        leave_hover();
        d.ph = IDLE;
        if (was_active && !src->dying) {
            ui_drag dr = drag_for(src, UI_DROP_NONE);
            ui_emit(src, UI_DRAG_END, &dr);
        }
        return false;
    }
    d.x = x;
    d.y = y;
    d.mods = mods;
    if (d.ph == CANCELLED)
        return true;
    if (d.ph == ARMED) {
        if (abs(x - d.sx) < THRESHOLD && abs(y - d.sy) < THRESHOLD)
            return true;
        if (!begin())
            return d.ph == IDLE && d.source != NULL ? false : true;
    }
    over(root);
    return true;
}

void ui__drag_release(ui_widget *root, int x, int y, unsigned mods)
{
    if (d.ph == IDLE || ui__root(d.source) != root)
        return;
    if (d.ph != ACTIVE) {
        d.ph = IDLE;
        return;
    }
    d.x = x;
    d.y = y;
    d.mods = mods;
    over(root);
    ui_widget *src = d.source, *tgt = d.target;
    ui_drop_effect eff = d.effect;
    stop_scroll();
    leave_hover();
    d.ph = IDLE;
    if (tgt != NULL && !tgt->dying && eff != UI_DROP_NONE) {
        ui_drag dr = drag_for(tgt, eff);
        ui_emit(tgt, UI_DROP, &dr);
    } else {
        eff = UI_DROP_NONE;
    }
    if (!src->dying) {
        ui_drag dr = drag_for(src, eff);
        ui_emit(src, UI_DRAG_END, &dr);
    }
}

bool ui__drag_key(ui_widget *root, int hid)
{
    if (hid != HID_ESC || d.ph != ACTIVE || ui__root(d.source) != root)
        return false;
    ui_widget *src = d.source;
    stop_scroll();
    leave_hover();
    d.ph = CANCELLED;
    d.target = NULL;
    ui_drag dr = drag_for(src, UI_DROP_NONE);
    ui_emit(src, UI_DRAG_END, &dr);
    return true;
}

void ui__drag_forget(ui_widget *w)
{
    if (d.ph == IDLE && d.timer < 0)
        return;
    if (w == d.scroll)
        stop_scroll();
    if (w == d.hover)
        d.hover = NULL;
    if (w == d.target) {
        d.target = NULL;
        d.effect = UI_DROP_NONE;
    }
    if (w == d.source) {
        // Hidden or disabled mid-drag: the drag ends as a drop on nothing. A
        // dying source gets no UI_DRAG_END (ui.h).
        bool end = d.ph == ACTIVE && !w->dying;
        ui_drag dr = drag_for(w, UI_DROP_NONE);
        stop_scroll();
        leave_hover();
        d.ph = IDLE;
        d.source = NULL;
        d.target = NULL;
        if (end)
            ui_emit(w, UI_DRAG_END, &dr);
    }
}

void ui__drag_reset(void)
{
    d = (typeof(d)){ .timer = -1 };
}
