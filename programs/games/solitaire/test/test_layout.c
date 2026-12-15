// Host tests of Solitaire's layout (task 9.4e5b).
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../sol_layout.h"

static sl_state fresh(void)
{
    sl_state s;
    memset(&s, 0, sizeof s);
    s.draw = 1;
    return s;
}

static void test_fixed_piles(void)
{
    sl_rect r = sl_stock_rect();
    assert(r.x == 3 && r.y == 14 && r.w == 35 && r.h == 50);
    sl_state s = fresh();
    r = sl_waste_rect(&s, 0);
    assert(r.x == 48 && r.y == 14);
    for (int f = 0; f < 4; f++) {
        r = sl_found_rect(f);
        assert(r.x == 3 + (3 + f) * 45 && r.y == 14);
    }
    assert(sl_found_rect(3).x + 35 <= 320);
}

static void test_waste_fan(void)
{
    sl_state s = fresh();
    s.waste = 5;
    assert(sl_waste_rect(&s, 4).x == 48);           // draw 1: no fan
    s.draw = 3;
    assert(sl_waste_rect(&s, 0).x == 48 && sl_waste_rect(&s, 1).x == 48);
    assert(sl_waste_rect(&s, 2).x == 48);           // first of the last three
    assert(sl_waste_rect(&s, 3).x == 58 && sl_waste_rect(&s, 4).x == 68);
    s.waste = 2;
    assert(sl_waste_rect(&s, 0).x == 48 && sl_waste_rect(&s, 1).x == 58);
}

static void test_tableau_rects(void)
{
    sl_state s = fresh();
    s.down[2] = 2;
    s.up[2] = 3;
    assert(sl_tab_rect(&s, 2, 0).y == 70);
    assert(sl_tab_rect(&s, 2, 1).y == 74);
    assert(sl_tab_rect(&s, 2, 2).y == 78);          // first face-up card
    assert(sl_tab_rect(&s, 2, 3).y == 90);
    assert(sl_tab_rect(&s, 2, 4).y == 102);
    assert(sl_tab_rect(&s, 2, 4).x == 3 + 2 * 45);
    assert(sl_tab_rect(&s, 5, 0).y == 70);          // an empty column's slot
}

static void test_squeeze(void)
{
    assert(sl_up_step(0, 5) == 12);
    // 6 down, 13 up (19 cards): the last card must end by row 239.
    sl_state s = fresh();
    s.down[0] = 6;
    s.up[0] = 13;
    int step = sl_up_step(6, 13);
    assert(step < 12 && step >= 6);
    sl_rect last = sl_tab_rect(&s, 0, 18);
    assert(last.y + last.h <= 240);
    // a column that cannot fit even at the minimum keeps the minimum
    assert(sl_up_step(6, 40) == 6);
    // exactly one card face up: normal
    assert(sl_up_step(6, 1) == 12);
}

static void test_hit(void)
{
    sl_state s = fresh();
    s.stock = 10;
    s.waste = 3;
    s.found[1] = 4;
    s.down[0] = 0; s.up[0] = 1;
    s.down[1] = 1; s.up[1] = 3;
    sl_hit h;

    h = sl_hit_test(&s, 10, 20);
    assert(h.kind == SL_STOCK);
    s.stock = 0;
    h = sl_hit_test(&s, 10, 20);
    assert(h.kind == SL_STOCK && h.card == -1);     // the empty stock still answers (redeal)
    h = sl_hit_test(&s, 50, 20);
    assert(h.kind == SL_WASTE && h.card == 2);
    h = sl_hit_test(&s, 3 + 4 * 45 + 5, 20);
    assert(h.kind == SL_FOUND && h.index == 1 && h.card == 3);
    h = sl_hit_test(&s, 3 + 3 * 45 + 5, 20);
    assert(h.kind == SL_FOUND && h.index == 0 && h.card == -1);
    h = sl_hit_test(&s, 1, 20);
    assert(h.kind == SL_NONE);

    // column 1: card 0 face down at y 70..119 (its strip 70-73), card 1 at 74, 2 at 86, 3 at 98
    int x = 3 + 45 + 4;
    assert(sl_hit_test(&s, x, 71).card == 0);
    assert(sl_hit_test(&s, x, 74).card == 1);
    assert(sl_hit_test(&s, x, 85).card == 1);       // its 12 px strip
    assert(sl_hit_test(&s, x, 86).card == 2);
    assert(sl_hit_test(&s, x, 98).card == 3);
    assert(sl_hit_test(&s, x, 147).card == 3);      // the last card is whole
    assert(sl_hit_test(&s, x, 148).kind == SL_NONE);// below the last card
    h = sl_hit_test(&s, 3 + 2 * 45 + 4, 80);
    assert(h.kind == SL_TABLEAU && h.index == 2 && h.card == -1);   // an empty column
    h = sl_hit_test(&s, 3 + 45 - 6, 80);            // the gap between columns 0 and 1
    assert(h.kind == SL_NONE);
}

static void test_drop(void)
{
    sl_state s = fresh();
    for (int c = 0; c < 7; c++) { s.down[c] = c; s.up[c] = 1; }
    s.found[2] = 1;
    sl_hit h;
    // Right over column 3's last card.
    sl_rect r = sl_tab_rect(&s, 3, 3);
    h = sl_drop_target(&s, r.x, r.y, SL_TABLEAU, 0);
    assert(h.kind == SL_TABLEAU && h.index == 3 && h.card == 3);
    // Between columns 3 and 4, nearer 4.
    h = sl_drop_target(&s, r.x + 30, r.y + 10, SL_TABLEAU, 0);
    assert(h.kind == SL_TABLEAU && h.index == 4);
    // The source is never chosen.
    h = sl_drop_target(&s, r.x, r.y, SL_TABLEAU, 3);
    assert(!(h.kind == SL_TABLEAU && h.index == 3));
    // On a foundation.
    sl_rect f = sl_found_rect(2);
    h = sl_drop_target(&s, f.x + 2, f.y + 2, SL_WASTE, 0);
    assert(h.kind == SL_FOUND && h.index == 2 && h.card == 0);
    // Nowhere (the top-left corner above the stock).
    h = sl_drop_target(&s, 0, 0, SL_WASTE, 0);
    assert(h.kind == SL_NONE);
    // Off the screen on the right.
    h = sl_drop_target(&s, 400, 100, SL_WASTE, 0);
    assert(h.kind == SL_NONE);
}

int main(void)
{
    test_fixed_piles();
    test_waste_fan();
    test_tableau_rects();
    test_squeeze();
    test_hit();
    test_drop();
    puts("test_layout: ok");
    return 0;
}
