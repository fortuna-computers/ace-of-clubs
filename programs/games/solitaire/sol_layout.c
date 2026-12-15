#include "sol_layout.h"

static sl_rect card_at(int x, int y) { return (sl_rect){ x, y, SL_CARD_W, SL_CARD_H }; }
static int col_x(int c) { return SL_X0 + c * SL_COL_STEP; }

static bool inside(sl_rect r, int x, int y)
{
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

static int overlap(sl_rect r, int x, int y)
{
    int w = (x + SL_CARD_W < r.x + r.w ? x + SL_CARD_W : r.x + r.w) - (x > r.x ? x : r.x);
    int h = (y + SL_CARD_H < r.y + r.h ? y + SL_CARD_H : r.y + r.h) - (y > r.y ? y : r.y);
    return w > 0 && h > 0 ? w * h : 0;
}

sl_rect sl_stock_rect(void) { return card_at(col_x(0), SL_TOP_Y); }

// Only the last 3 cards (draw 3) or the last one (draw 1) are fanned; the
// ones below sit on the base spot.
sl_rect sl_waste_rect(const sl_state *s, int i)
{
    int shown = s->draw == 3 ? 3 : 1;
    if (shown > s->waste)
        shown = s->waste;
    int first = s->waste - shown;
    int fan = i > first ? i - first : 0;
    return card_at(col_x(1) + fan * SL_FAN_STEP, SL_TOP_Y);
}

sl_rect sl_found_rect(int f) { return card_at(col_x(3 + f), SL_TOP_Y); }

int sl_up_step(int down, int up)
{
    if (up < 2)
        return SL_UP_STEP;
    int room = SL_BOTTOM - SL_CARD_H - SL_TAB_Y - down * SL_DOWN_STEP;   // last card's y offset allowed
    int step = room / (up - 1);
    if (step > SL_UP_STEP)
        step = SL_UP_STEP;
    if (step < SL_MIN_UP_STEP)
        step = SL_MIN_UP_STEP;
    return step;
}

sl_rect sl_tab_rect(const sl_state *s, int col, int i)
{
    int down = s->down[col], up = s->up[col];
    int y = SL_TAB_Y;
    if (i < 0)
        i = 0;
    if (i <= down)
        y += i * SL_DOWN_STEP;
    else
        y += down * SL_DOWN_STEP + (i - down) * sl_up_step(down, up);
    return card_at(col_x(col), y);
}

sl_hit sl_hit_test(const sl_state *s, int x, int y)
{
    sl_hit none = { SL_NONE, 0, -1 };
    if (inside(sl_stock_rect(), x, y))
        return (sl_hit){ SL_STOCK, 0, s->stock - 1 };
    // The waste's top card only: it is the only one playable.
    if (inside(s->waste ? sl_waste_rect(s, s->waste - 1) : card_at(col_x(1), SL_TOP_Y), x, y))
        return (sl_hit){ SL_WASTE, 0, s->waste - 1 };
    for (int f = 0; f < 4; f++)
        if (inside(sl_found_rect(f), x, y))
            return (sl_hit){ SL_FOUND, f, s->found[f] - 1 };
    for (int c = 0; c < 7; c++) {
        int n = s->down[c] + s->up[c];
        if (n == 0) {
            if (inside(sl_tab_rect(s, c, 0), x, y))
                return (sl_hit){ SL_TABLEAU, c, -1 };
            continue;
        }
        for (int i = n - 1; i >= 0; i--)        // front-most (last) card first
            if (inside(sl_tab_rect(s, c, i), x, y))
                return (sl_hit){ SL_TABLEAU, c, i };
    }
    return none;
}

sl_hit sl_drop_target(const sl_state *s, int x, int y, enum sl_kind from_kind, int from_index)
{
    sl_hit best = { SL_NONE, 0, -1 };
    int best_area = 0;
    for (int f = 0; f < 4; f++) {
        if (from_kind == SL_FOUND && from_index == f)
            continue;
        int a = overlap(sl_found_rect(f), x, y);
        if (a > best_area) {
            best_area = a;
            best = (sl_hit){ SL_FOUND, f, s->found[f] - 1 };
        }
    }
    for (int c = 0; c < 7; c++) {
        if (from_kind == SL_TABLEAU && from_index == c)
            continue;
        int n = s->down[c] + s->up[c];
        int a = overlap(sl_tab_rect(s, c, n ? n - 1 : 0), x, y);
        if (a > best_area) {
            best_area = a;
            best = (sl_hit){ SL_TABLEAU, c, n - 1 };
        }
    }
    return best;
}
