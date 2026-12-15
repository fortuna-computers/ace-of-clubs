// Menus (task 9.1.1): a window's menu set as MENU_SET sent it, checked and
// kept; where the bar's titles, the drop-downs and the submenus go on the
// screen; shortcut lookup and text; and the navigation rules (mouse and
// keys). Plain C, host-tested (test/test_wm_menu.c). wm_menubar.c puts it
// on the card.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "wm_proto.h"

#define WM_BAR_LEFT 24             // the bar's left gap (the Start icon's place, task 9.1.2)
#define WM_MENU_RIGHT_MAX 4        // titles flush right (the Windows, Wi-Fi and volume icons, the clock)

// HID key codes the menus use.
enum {
    WM_HID_ENTER = 0x28,
    WM_HID_ESC = 0x29,
    WM_HID_TAB = 0x2B,
    WM_HID_F1 = 0x3A,
    WM_HID_F10 = 0x43,
    WM_HID_F12 = 0x45,
    WM_HID_HOME = 0x4A,
    WM_HID_RIGHT = 0x4F,
    WM_HID_LEFT = 0x50,
    WM_HID_DOWN = 0x51,
    WM_HID_UP = 0x52,
    WM_HID_KP_ENTER = 0x58,
};

// One item, checked.
typedef struct {
    uint8_t depth, flags, mods;
    uint16_t id;
    uint32_t key;                  // 0, a character, or WM_KEY_HID(code)
    const char *label;             // into the menu's own copy of the bytes
    int16_t parent;                // its title or submenu parent; -1 for titles
    bool has_children;             // a title, or a submenu's parent
    bool disabled;                 // it or a parent is disabled
} wm_menu_entry;

typedef struct {
    int n;
    uint8_t *bytes;                // the items' bytes, owned
    wm_menu_entry items[];
} wm_menu;

// Check MENU_SET's items (len bytes holding count items) and keep them.
// 0 and *out (NULL for count 0), or -EINVAL with why ("item 7: depth jumps
// 0 -> 2"), or -ENOMEM.
int wm_menu_parse(const uint8_t *bytes, size_t len, uint16_t count, wm_menu **out, char *why,
                  size_t size);
void wm_menu_free(wm_menu *m);

// A popup menu's items (MENU_POPUP, task 9.2.9: no titles, depth 0 items, 1
// submenu items), checked as MENU_SET's and kept as a menu with a title of
// its own (item 0, no label) above them, their depths one more. Also
// refused: no items, none that can be picked (separators, disabled items).
int wm_menu_popup_parse(const uint8_t *bytes, size_t len, uint16_t count, wm_menu **out,
                        char *why, size_t size);

// The menus parts[0..n-1] (NULL: none) one after the other, as one menu
// with its own copy of the labels (the bar's: the WM's titles around the
// focused window's, task 9.1.2). first[i] is where part i starts, first[n]
// the total. NULL: no memory.
wm_menu *wm_menu_join(const wm_menu *const parts[], int n, int first[]);

// ---- Layout -------------------------------------------------------------

typedef struct {
    int font_w, font_h;            // the theme font's cell
    int bar_h;                     // the bar (font height + 4)
    int row_h;                     // an item row (font height + 2)
    int shadow;                    // menus' shadow width, 0: none
    int screen_w, screen_h;
    // The WM's own titles (task 9.1.2), 0 for none: the first title at x 0,
    // left_w wide; the last right_n titles flush right, right_w[] wide.
    int left_w;
    int right_n;
    int right_w[WM_MENU_RIGHT_MAX];
    int desks_w;                   // room left of the right titles for the desktop cells (task 9.14b); they are not menu titles
} wm_menu_metrics;

// The bar's titles that fit, left to right: the left one, then the others
// from WM_BAR_LEFT up to the right ones (those that don't fit are left
// out), then the right ones.
typedef struct {
    int n;
    int16_t item[WM_MENU_TITLES_MAX + 1 + WM_MENU_RIGHT_MAX];   // the program's, the WM's
    int16_t x[WM_MENU_TITLES_MAX + 1 + WM_MENU_RIGHT_MAX], w[WM_MENU_TITLES_MAX + 1 + WM_MENU_RIGHT_MAX];
} wm_menu_titles;

void wm_menu_bar_layout(const wm_menu *m, const wm_menu_metrics *mx, wm_menu_titles *out);

// A drop-down or submenu: its window on screen (shadow included), its rows
// (cut at the screen's bottom), and its text columns.
typedef struct {
    int parent;                    // the title or submenu parent it lists
    wm_rect r;
    int n;
    int16_t item[WM_MENU_ITEMS_MAX];
    int16_t y[WM_MENU_ITEMS_MAX], h[WM_MENU_ITEMS_MAX];   // in the window
    int w;                         // without the shadow
    int label_x, shortcut_x, arrow_x;
} wm_menu_list;

// title's drop-down, below its place in the bar (shifted left at the
// screen's right edge).
void wm_menu_drop_layout(const wm_menu *m, const wm_menu_titles *t, int title,
                         const wm_menu_metrics *mx, wm_menu_list *out);
// parent's submenu, beside its row in drop (on the left when the right has
// no room).
void wm_menu_sub_layout(const wm_menu *m, const wm_menu_list *drop, int parent,
                        const wm_menu_metrics *mx, wm_menu_list *out);

// A popup menu's list (wm_menu_popup_parse's title 0) with its top-left at
// screen (x, y): to the left of the point past the screen's right edge,
// above it past the bottom, never over the bar (then cut at the bottom).
void wm_menu_popup_layout(const wm_menu *m, int x, int y, const wm_menu_metrics *mx,
                          wm_menu_list *out);

// ---- Shortcuts ----------------------------------------------------------

// The item whose shortcut is this key press (exact modifiers; characters
// compared case-folded, HID keys by code): its index, *disabled when the
// item can't be picked (the key is then swallowed). -1: none.
int wm_menu_shortcut(const wm_menu *m, uint8_t mods, uint8_t hid, uint32_t ch, bool *disabled);

// "Ctrl+Shift+S", "F5", "Del".
void wm_menu_shortcut_text(uint8_t mods, uint32_t key, char *buf, size_t size);

// ---- Navigation ---------------------------------------------------------

typedef struct {
    int title;                     // the open title's item, -1: closed
    int item;                      // the highlighted drop-down item, -1: none
    int sub;                       // the open submenu's parent, -1: none
    int sub_item;                  // the highlighted submenu item, -1: none
    bool held;                     // a button held since a press on the menus
    // A popup menu (task 9.2.9): title is its own 0, its list at (x, y), no
    // bar; fresh until a press, or the pointer leaving the point by more
    // than WM_MENU_POPUP_SLOP (the release of the press that opened it then
    // picks nothing).
    bool popup, fresh;
    int16_t x, y;
} wm_menu_state;

#define WM_MENU_POPUP_SLOP 4

#define WM_MENU_CLOSED ((wm_menu_state){ .title = -1, .item = -1, .sub = -1, .sub_item = -1 })

typedef enum { WM_MENU_PRESS, WM_MENU_RELEASE, WM_MENU_MOTION } wm_menu_pointer_kind;

typedef struct {
    int pick;                      // the item picked (the menus then close), -1: none
    bool closed;                   // the menus closed
    bool swallow;                  // a press outside: it closed them and goes nowhere
} wm_menu_out;

// A pointer event at screen (x, y). A press on a title opens it (or closes
// it, when it is the open one); a release over an item picks it; motion
// switches titles and opens submenus; a press outside closes everything.
wm_menu_out wm_menu_pointer(wm_menu_state *s, const wm_menu *m, const wm_menu_metrics *mx,
                            wm_menu_pointer_kind kind, int x, int y);

// Open a popup menu (wm_menu_popup_parse's) at screen (x, y), nothing
// highlighted. The rules then are the bar's, but: no titles (Left and Right
// don't leave the list), Esc in a submenu goes back to the top level.
void wm_menu_open_popup(wm_menu_state *s, int x, int y);

// F10: open the first title, its first item highlighted. false: no menus.
bool wm_menu_open_keys(wm_menu_state *s, const wm_menu *m, const wm_menu_metrics *mx);

// Open title from the keyboard (F10 on a given title): its first item
// highlighted.
void wm_menu_open_title_keys(wm_menu_state *s, const wm_menu *m, int title);

// A key press while the menus are open: arrows, Enter, Esc and F10.
wm_menu_out wm_menu_key(wm_menu_state *s, const wm_menu *m, const wm_menu_metrics *mx,
                        uint8_t hid);

// Whether item can be picked or highlighted (not a separator, not disabled).
bool wm_menu_selectable(const wm_menu *m, int item);

// The number of characters (UTF-8) of s.
int wm_menu_chars(const char *s);
