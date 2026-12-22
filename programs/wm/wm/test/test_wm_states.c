// Host unit tests for the window states' rules (wm_states.c): the MRU
// order, the Alt+Tab switcher, maximize and restore rectangles. Run with
// `make test` in kernel/.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "wm_menu.h"
#include "wm_states.h"

#define SHIFT 0x01
#define CTRL 0x02
#define ALT 0x04

static uint16_t owner_table(void *ctx, uint16_t id)
{
    const uint16_t *owned = ctx;
    return id < 16 ? owned[id] : 0;
}

static bool odd(void *ctx, uint16_t id)
{
    (void)ctx;
    return id % 2 == 1;
}

static void test_mru(void)
{
    wm_mru m = { 0 };
    wm_mru_front(&m, 4);   // new windows, each focused
    wm_mru_front(&m, 5);
    wm_mru_front(&m, 6);
    assert(m.n == 3 && m.ids[0] == 6 && m.ids[1] == 5 && m.ids[2] == 4);
    wm_mru_front(&m, 4);   // focused again
    assert(m.n == 3 && m.ids[0] == 4 && m.ids[1] == 6 && m.ids[2] == 5);
    wm_mru_back(&m, 4);    // minimized
    assert(m.n == 3 && m.ids[0] == 6 && m.ids[1] == 5 && m.ids[2] == 4);
    assert(wm_mru_first(&m, odd, NULL) == 5);
    wm_mru_remove(&m, 5);   // destroyed
    assert(m.n == 2 && m.ids[0] == 6 && m.ids[1] == 4);
    assert(wm_mru_first(&m, odd, NULL) == 0);
    wm_mru_remove(&m, 99);   // not there: nothing
    assert(m.n == 2);
    wm_mru_back(&m, 7);      // not there: added
    assert(m.n == 3 && m.ids[2] == 7);
}

static FcEvent key(uint8_t hid, bool pressed, uint8_t mods)
{
    return (FcEvent){ .type = FC_EV_KEYBOARD, .pressed = pressed, .modifiers = mods,
                      .key = { .hid = hid } };
}

static wm_switch_action press(wm_switch *s, uint8_t hid, uint8_t mods, const uint16_t *mru, int n)
{
    FcEvent ev = key(hid, true, mods);
    return wm_switch_key(s, &ev, mru, n, mru[0]);
}

static wm_switch_action release(wm_switch *s, uint8_t hid, uint8_t mods)
{
    FcEvent ev = key(hid, false, mods);
    return wm_switch_key(s, &ev, NULL, 0, 0);
}

static void test_switcher(void)
{
    const uint16_t mru[] = { 10, 11, 12 };
    wm_switch s = { 0 };

    // Keys that aren't Alt+Tab pass while it's closed.
    assert(press(&s, WM_HID_TAB, 0, mru, 3) == WM_SWITCH_PASS);
    assert(press(&s, WM_HID_TAB, CTRL | ALT, mru, 3) == WM_SWITCH_PASS);
    assert(press(&s, 0x04, ALT, mru, 3) == WM_SWITCH_PASS);
    assert(release(&s, WM_HID_LEFT_ALT, 0) == WM_SWITCH_PASS);
    assert(!s.open);

    // A quick Alt+Tab: the previous window.
    assert(press(&s, WM_HID_TAB, ALT, mru, 3) == WM_SWITCH_OPENED);
    assert(s.open && s.n == 3 && s.choice == 1);
    assert(release(&s, WM_HID_TAB, ALT) == WM_SWITCH_PASS);
    assert(release(&s, WM_HID_LEFT_ALT, 0) == WM_SWITCH_CHOSEN);
    assert(!s.open && s.ids[s.choice] == 11);

    // Held: Tab, Tab (wraps), Shift+Tab (wraps back), arrows, other keys.
    assert(press(&s, WM_HID_TAB, ALT, mru, 3) == WM_SWITCH_OPENED);
    assert(press(&s, WM_HID_TAB, ALT, mru, 3) == WM_SWITCH_MOVED && s.choice == 2);
    assert(press(&s, WM_HID_TAB, ALT, mru, 3) == WM_SWITCH_MOVED && s.choice == 0);
    assert(press(&s, WM_HID_TAB, ALT | SHIFT, mru, 3) == WM_SWITCH_MOVED && s.choice == 2);
    assert(press(&s, WM_HID_DOWN, ALT, mru, 3) == WM_SWITCH_MOVED && s.choice == 0);
    assert(press(&s, WM_HID_UP, ALT, mru, 3) == WM_SWITCH_MOVED && s.choice == 2);
    assert(press(&s, 0x04, ALT, mru, 3) == WM_SWITCH_TAKEN && s.choice == 2);   // 'a'
    assert(press(&s, 0xE1, ALT, mru, 3) == WM_SWITCH_TAKEN);                    // Shift
    assert(release(&s, 0x04, ALT) == WM_SWITCH_PASS);
    assert(release(&s, WM_HID_RIGHT_ALT, 0) == WM_SWITCH_CHOSEN && s.ids[s.choice] == 12);

    // Alt+Shift+Tab: the last one. Esc cancels.
    assert(press(&s, WM_HID_TAB, ALT | SHIFT, mru, 3) == WM_SWITCH_OPENED && s.choice == 2);
    assert(press(&s, WM_HID_ESC, ALT, mru, 3) == WM_SWITCH_CANCELLED && !s.open);
    assert(release(&s, WM_HID_LEFT_ALT, 0) == WM_SWITCH_PASS);

    // One window, or none: taken, nothing opens.
    assert(press(&s, WM_HID_TAB, ALT, mru, 1) == WM_SWITCH_TAKEN && !s.open);
    assert(press(&s, WM_HID_TAB, ALT, mru, 0) == WM_SWITCH_TAKEN && !s.open);

    // The focus elsewhere (the desktop): the first window is the choice.
    FcEvent ev = key(WM_HID_TAB, true, ALT);
    assert(wm_switch_key(&s, &ev, mru, 3, 0) == WM_SWITCH_OPENED && s.choice == 0);
    wm_switch_cancel(&s);
    assert(!s.open);

    // Scrolling keeps the choice in view.
    uint16_t many[20];
    for (int i = 0; i < 20; i++)
        many[i] = (uint16_t)(100 + i);
    assert(press(&s, WM_HID_TAB, ALT | SHIFT, many, 20) == WM_SWITCH_OPENED);
    assert(s.choice == 19 && s.top == 19 - WM_SWITCH_ROWS + 1);
    assert(press(&s, WM_HID_TAB, ALT, many, 20) == WM_SWITCH_MOVED);
    assert(s.choice == 0 && s.top == 0);
    for (int i = 0; i < WM_SWITCH_ROWS; i++)
        press(&s, WM_HID_DOWN, ALT, many, 20);
    assert(s.choice == WM_SWITCH_ROWS && s.top == 1);
    wm_switch_cancel(&s);
}

static void test_rects(void)
{
    wm_rect a = wm_work_area(640, 480, 18);
    assert(a.x == 0 && a.y == 18 && a.w == 640 && a.h == 462);

    // Font 0 -> a taller font: the title bar grows, the client part stays.
    FcInsets small = { .top = 20, .left = 1, .bottom = 3, .right = 3 };
    FcInsets big = { .top = 24, .left = 1, .bottom = 3, .right = 3 };
    wm_rect r = wm_reframe((wm_rect){ 100, 50, 204, 123 }, small, big, 22);
    assert(r.x == 100 && r.y == 46 && r.w == 204 && r.h == 127);   // client at 101,70 200x100
    // Pushed below a taller bar: the top stops at it.
    r = wm_reframe((wm_rect){ 0, 18, 204, 123 }, small, big, 22);
    assert(r.y == 22 && r.h == 127);
    // Back: same client part.
    r = wm_reframe((wm_rect){ 100, 46, 204, 127 }, big, small, 18);
    assert(r.x == 100 && r.y == 50 && r.w == 204 && r.h == 123);

    // A maximized window has no frame, and neither has one minimized from
    // that state (task 9.20); the restore rectangle stays framed, and a font
    // change reframes it to the same client part.
    assert(wm_state_frameless(WM_STATE_MAXIMIZED, WM_STATE_NORMAL));
    assert(wm_state_frameless(WM_STATE_MINIMIZED, WM_STATE_MAXIMIZED));
    assert(!wm_state_frameless(WM_STATE_MINIMIZED, WM_STATE_NORMAL));
    assert(!wm_state_frameless(WM_STATE_NORMAL, WM_STATE_MAXIMIZED));   // unminimize is only read while minimized
    wm_rect normal = wm_reframe((wm_rect){ 100, 50, 204, 123 }, small, big, 22);
    assert(normal.w - big.left - big.right == 200 && normal.h - big.top - big.bottom == 100);
}

// A new window moved to fit the work area (18.19.1).
static void test_fit(void)
{
    wm_rect work = { 0, 18, 640, 462 };
    wm_rect r = wm_fit((wm_rect){ 24, 24, 300, 200 }, work);   // fits: unchanged
    assert(r.x == 24 && r.y == 24 && r.w == 300 && r.h == 200);
    r = wm_fit((wm_rect){ 24, 24, 628, 200 }, work);           // too far right
    assert(r.x == 12 && r.y == 24);
    r = wm_fit((wm_rect){ 24, 300, 300, 200 }, work);          // too far down
    assert(r.x == 24 && r.y == 280);
    r = wm_fit((wm_rect){ 400, 400, 300, 200 }, work);         // both
    assert(r.x == 340 && r.y == 280);
    r = wm_fit((wm_rect){ 24, 24, 700, 200 }, work);           // wider than the work area
    assert(r.x == 0 && r.w == 700);
    r = wm_fit((wm_rect){ 24, 24, 300, 500 }, work);           // higher
    assert(r.y == 18 && r.h == 500);
}

// Modal dialogs (task 9.2.12a): placement and the chain's top.
static void test_modal(void)
{
    wm_rect work = { 0, 20, 640, 460 };
    wm_rect r = wm_center_over((wm_rect){ 100, 100, 300, 200 }, 100, 50, work);
    assert(r.x == 200 && r.y == 175 && r.w == 100 && r.h == 50);
    // Near the screen's edges: moved inside the work area.
    r = wm_center_over((wm_rect){ 560, 400, 100, 100 }, 200, 150, work);
    assert(r.x == 440 && r.y == 330);
    r = wm_center_over((wm_rect){ -80, 20, 100, 40 }, 200, 150, work);
    assert(r.x == 0 && r.y == 20);
    // Bigger than the work area: its top-left corner.
    r = wm_center_over((wm_rect){ 100, 100, 300, 200 }, 700, 500, work);
    assert(r.x == 0 && r.y == 20 && r.w == 700 && r.h == 500);
    // No owner: centered on the work area.
    r = wm_center_over(work, 200, 100, work);
    assert(r.x == 220 && r.y == 200);

    // dialog_of from a table: owned[id] is id's newest dialog.
    static uint16_t owned[16];
    memset(owned, 0, sizeof owned);
    assert(wm_modal_top(1, owner_table, owned) == 1);   // no dialog
    owned[1] = 2, owned[2] = 3, owned[3] = 4;           // a chain of 3
    assert(wm_modal_top(1, owner_table, owned) == 4);
    assert(wm_modal_top(3, owner_table, owned) == 4);
    owned[5] = 7;                                      // two on 5: the newest, 7
    assert(wm_modal_top(5, owner_table, owned) == 7);
    owned[3] = 15;                                     // broken: 15 isn't in the table
    assert(wm_modal_top(1, owner_table, owned) == 15);
    owned[8] = 9, owned[9] = 8;                        // a cycle: the guard stops it
    uint16_t top = wm_modal_top(8, owner_table, owned);
    assert(top == 8 || top == 9);
}

static void test_title(void)
{
    // 200 wide, edge 1, title 16, shadow 3, boxes 48 wide: the title is
    // x 1..148 (200 - 48 - 1 - 3 = 148, exclusive), y 1..16.
    assert(wm_on_title(200, 1, 1, 1, 16, 3, 48));
    assert(wm_on_title(200, 147, 16, 1, 16, 3, 48));
    assert(!wm_on_title(200, 148, 5, 1, 16, 3, 48));    // the minimize box
    assert(!wm_on_title(200, 0, 5, 1, 16, 3, 48));      // the left edge
    assert(!wm_on_title(200, 50, 0, 1, 16, 3, 48));     // the top edge
    assert(!wm_on_title(200, 50, 17, 1, 16, 3, 48));    // the line under the title
    assert(!wm_on_title(200, 50, -2, 1, 16, 3, 48));
    // One box (a dialog, 16 wide): more title.
    assert(wm_on_title(200, 170, 5, 1, 16, 3, 16));
    assert(!wm_on_title(200, 180, 5, 1, 16, 3, 16));
}

static void test_force_close(void)
{
    assert(!win_force_close(5000, 0, 0));          // never asked
    assert(!win_force_close(5999, 5000, 100));     // too soon
    assert(win_force_close(6000, 5000, 100));      // 1000 ms
    assert(!win_force_close(6500, 5000, 5400));    // a window opened since
    assert(win_force_close(9000, 5000, 4999));
}

int main(void)
{
    test_force_close();
    test_title();
    test_mru();
    test_switcher();
    test_rects();
    test_fit();
    test_modal();
    printf("test_wm_states: all passed\n");
    return 0;
}
