// Menus: checks, layout, shortcuts and navigation (wm_menu.h).
#include "wm_menu.h"
#include "wm_desks.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wm_route.h"

#define MODS 0x0F                  // Shift, Ctrl, Alt, Super
#define SEPARATOR_H 6              // a separator's row
#define PAD 2                      // a list's edge plus a pixel, top and bottom

// ---- Checks ---------------------------------------------------------------

static int refuse(char *why, size_t size, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(why, size, fmt, ap);
    va_end(ap);
    return -EINVAL;
}

// Characters compared case-folded: ASCII and Latin-1 letters.
static uint32_t fold(uint32_t ch)
{
    if ((ch >= 'a' && ch <= 'z') || (ch >= 0xE0 && ch <= 0xFE && ch != 0xF7))
        return ch - 0x20;
    return ch;
}

static bool is_hid(uint32_t key)
{
    return (key & WM_KEY_HID_FLAG) != 0;
}

// The WM's own keys, which no shortcut may take: F10 (any modifiers but
// Shift: Shift+F10 is the program's context menu key, task 9.2.9),
// Ctrl+Alt+Backspace and Ctrl+Alt+W (as the escape keys: Ctrl and Alt, any
// others), Alt+Tab and Alt+Shift+Tab (task 9.1.3), and the desktop keys
// Alt+1..4 and Alt+Shift+1..4 (task 9.14a).
static const char *reserved(uint8_t mods, uint32_t key)
{
    uint32_t hid = is_hid(key) ? key & 0xFF : 0;
    uint32_t ch = is_hid(key) ? 0 : fold(key);
    bool ctrl_alt = (mods & (WM_MOD_CTRL | WM_MOD_ALT)) == (WM_MOD_CTRL | WM_MOD_ALT);
    if (hid == WM_HID_F10 && !(mods & WM_MOD_SHIFT))
        return "F10";
    if (ctrl_alt && (hid == WM_HID_BACKSPACE || ch == '\b'))
        return "Ctrl+Alt+Backspace";
    if (ctrl_alt && (hid == WM_HID_W || ch == 'W'))
        return "Ctrl+Alt+W";
    if ((mods == WM_MOD_ALT || mods == (WM_MOD_ALT | WM_MOD_SHIFT))
        && (hid == WM_HID_TAB || ch == '\t'))
        return "Alt+Tab";
    if (wm_desk_reserved(mods, key))
        return "Alt+1..4";
    return NULL;
}

static bool same_shortcut(const wm_menu_entry *a, const wm_menu_entry *b)
{
    if ((a->mods & MODS) != (b->mods & MODS) || is_hid(a->key) != is_hid(b->key))
        return false;
    return is_hid(a->key) ? a->key == b->key : fold(a->key) == fold(b->key);
}

// The checks that need the whole list: empty titles and submenus,
// shortcuts on titles and parents, duplicates.
static int check_tree(const wm_menu *m, int first, char *why, size_t size)
{
    for (int i = first; i < m->n; i++) {
        const wm_menu_entry *e = &m->items[i];
        if (e->depth == 0 && !e->has_children)
            return refuse(why, size, "item %d: title \"%s\" has no items", i - first, e->label);
        if (e->has_children) {
            if (e->flags & WM_MENU_SEPARATOR)
                return refuse(why, size, "item %d: a separator with a submenu", i - first);
            bool any = false;
            for (int j = i + 1; j < m->n && m->items[j].depth > e->depth; j++)
                any |= m->items[j].parent == i && !(m->items[j].flags & WM_MENU_SEPARATOR);
            if (!any)
                return refuse(why, size, "item %d: \"%s\" lists only separators", i - first,
                              e->label);
            if (e->key != 0)
                return refuse(why, size, "item %d: a shortcut on %s", i - first,
                              e->depth == 0 ? "a title" : "a submenu's parent");
        }
        if (e->key == 0 || (e->flags & WM_MENU_SEPARATOR))
            continue;
        for (int j = first; j < i; j++) {
            const wm_menu_entry *o = &m->items[j];
            if (o->key != 0 && !(o->flags & WM_MENU_SEPARATOR) && same_shortcut(e, o)) {
                char text[32];
                wm_menu_shortcut_text(e->mods, e->key, text, sizeof text);
                return refuse(why, size, "item %d: shortcut %s already on item %d", i - first, text,
                              j - first);
            }
        }
    }
    return 0;
}

// The items' checks and the entries, after first entries of the caller's
// (0, or 1 for a popup menu's own title, task 9.2.9). Item numbers and
// depths in the reasons are the sender's.
static int parse_items(wm_menu *m, int first, int count, size_t len, char *why, size_t size)
{
    uint8_t *copy = m->bytes;
    int r = 0, titles = 0;
    int16_t last_at[WM_MENU_DEPTH_MAX + 1] = { -1, -1, -1 };   // the latest item of each depth
    if (first > 0)
        last_at[0] = 0;
    size_t at = 0;
    for (int k = 0; k < count && r == 0; k++) {
        int i = first + k;
        wm_menu_item it;
        if (!wm_menu_decode(copy, len, &at, &it)) {
            r = refuse(why, size, "item %d: the bytes end in it", k);
            break;
        }
        if (it.depth > WM_MENU_DEPTH_MAX - first) {
            r = refuse(why, size, "item %d: depth %u over %d", k, it.depth,
                       WM_MENU_DEPTH_MAX - first);
            break;
        }
        wm_menu_entry *e = &m->items[i];
        *e = (wm_menu_entry){ .depth = (uint8_t)(it.depth + first), .flags = it.flags,
                              .mods = it.mods & MODS, .id = it.id, .key = it.key,
                              .label = it.label, .parent = -1 };
        int prev = i == 0 ? -1 : m->items[i - 1].depth;
        size_t bytes_max = e->depth == 0 ? WM_MENU_TITLE_LABEL_MAX : WM_MENU_LABEL_MAX;
        bool separator = (e->flags & WM_MENU_SEPARATOR) != 0;
        const char *taken = e->key != 0 ? reserved(e->mods, e->key) : NULL;
        if (i == 0 && e->depth != 0)
            r = refuse(why, size, "item 0: depth %u, not a title", e->depth);
        else if (e->depth > prev + 1)
            r = refuse(why, size, "item %d: depth jumps %d -> %u", k, prev - first,
                       e->depth - first);
        else if (e->depth == 0 && separator)
            r = refuse(why, size, "item %d: a separator as a title", k);
        else if (e->depth == 0 && e->label[0] == '\0')
            r = refuse(why, size, "item %d: an empty title", k);
        else if (e->depth == 0 && ++titles > WM_MENU_TITLES_MAX)
            r = refuse(why, size, "item %d: more than %d titles", k, WM_MENU_TITLES_MAX);
        else if (strlen(e->label) > bytes_max)
            r = refuse(why, size, "item %d: a label of %zu bytes, over %zu", k, strlen(e->label),
                       bytes_max);
        else if (is_hid(e->key) && (e->key & ~WM_KEY_HID_FLAG) > 0xFF)
            r = refuse(why, size, "item %d: key 0x%08X: not a HID code", k, (unsigned)e->key);
        else if (taken != NULL && !separator)
            r = refuse(why, size, "item %d: %s is the window manager's key", k, taken);
        if (r != 0)
            break;
        if (separator)
            e->key = 0;
        last_at[e->depth] = (int16_t)i;
        if (e->depth > 0) {
            e->parent = last_at[e->depth - 1];
            wm_menu_entry *p = &m->items[e->parent];
            p->has_children = true;
            e->disabled = p->disabled;
        }
        e->disabled |= (e->flags & WM_MENU_DISABLED) != 0;
    }
    if (r == 0 && at != len)
        r = refuse(why, size, "%zu bytes after the last item", len - at);
    return r;
}

// count items from bytes after first entries (left zeroed for the caller).
static int parse(const uint8_t *bytes, size_t len, int first, uint16_t count, wm_menu **out,
                 char *why, size_t size)
{
    *out = NULL;
    if (count > WM_MENU_ITEMS_MAX - first)
        return refuse(why, size, "%u items, more than %d", count, WM_MENU_ITEMS_MAX - first);
    int n = first + count;
    wm_menu *m = calloc(1, sizeof *m + (size_t)n * sizeof m->items[0]);
    uint8_t *copy = malloc(len > 0 ? len : 1);
    if (m == NULL || copy == NULL) {
        free(m);
        free(copy);
        return -ENOMEM;
    }
    memcpy(copy, bytes, len);
    m->bytes = copy;
    m->n = n;
    if (first > 0)
        m->items[0] = (wm_menu_entry){ .label = "", .parent = -1 };
    int r = parse_items(m, first, count, len, why, size);
    if (r != 0) {
        wm_menu_free(m);
        return r;
    }
    *out = m;
    return 0;
}

int wm_menu_parse(const uint8_t *bytes, size_t len, uint16_t count, wm_menu **out, char *why,
                  size_t size)
{
    *out = NULL;
    if (count == 0)
        return len == 0 ? 0 : refuse(why, size, "count 0, but %zu bytes of items", len);
    int r = parse(bytes, len, 0, count, out, why, size);
    if (r == 0 && (r = check_tree(*out, 0, why, size)) != 0) {
        wm_menu_free(*out);
        *out = NULL;
    }
    return r;
}

int wm_menu_popup_parse(const uint8_t *bytes, size_t len, uint16_t count, wm_menu **out,
                        char *why, size_t size)
{
    *out = NULL;
    if (count == 0)
        return refuse(why, size, "no items");
    int r = parse(bytes, len, 1, count, out, why, size);
    if (r != 0)
        return r;
    wm_menu *m = *out;
    bool pickable = false;
    for (int i = 1; i < m->n; i++)
        pickable |= wm_menu_selectable(m, i) && !m->items[i].has_children;
    if (!pickable)
        r = refuse(why, size, "no item can be picked");
    else
        r = check_tree(m, 1, why, size);
    if (r != 0) {
        wm_menu_free(m);
        *out = NULL;
    }
    return r;
}

void wm_menu_free(wm_menu *m)
{
    if (m == NULL)
        return;
    free(m->bytes);
    free(m);
}

wm_menu *wm_menu_join(const wm_menu *const parts[], int n, int first[])
{
    int count = 0;
    size_t bytes = 0;
    for (int i = 0; i < n; i++) {
        first[i] = count;
        for (int j = 0; parts[i] != NULL && j < parts[i]->n; j++)
            bytes += strlen(parts[i]->items[j].label) + 1;
        count += parts[i] != NULL ? parts[i]->n : 0;
    }
    first[n] = count;
    wm_menu *m = calloc(1, sizeof *m + (size_t)count * sizeof m->items[0]);
    char *text = malloc(bytes > 0 ? bytes : 1);
    if (m == NULL || text == NULL) {
        free(m);
        free(text);
        return NULL;
    }
    m->bytes = (uint8_t *)text;
    m->n = count;
    for (int i = 0; i < n; i++) {
        for (int j = 0; parts[i] != NULL && j < parts[i]->n; j++) {
            wm_menu_entry *e = &m->items[first[i] + j];
            *e = parts[i]->items[j];
            if (e->parent >= 0)
                e->parent = (int16_t)(e->parent + first[i]);
            size_t len = strlen(e->label) + 1;
            memcpy(text, e->label, len);
            e->label = text;
            text += len;
        }
    }
    return m;
}

// ---- Layout -------------------------------------------------------------

int wm_menu_chars(const char *s)
{
    int n = 0;
    for (; *s != '\0'; s++)
        n += (*s & 0xC0) != 0x80;
    return n;
}

static void place_title(wm_menu_titles *out, int item, int x, int w)
{
    out->item[out->n] = (int16_t)item;
    out->x[out->n] = (int16_t)x;
    out->w[out->n] = (int16_t)w;
    out->n++;
}

void wm_menu_bar_layout(const wm_menu *m, const wm_menu_metrics *mx, wm_menu_titles *out)
{
    out->n = 0;
    int16_t title[WM_MENU_TITLES_MAX + 1 + WM_MENU_RIGHT_MAX];
    int n = 0;
    for (int i = 0; m != NULL && i < m->n; i++) {
        if (m->items[i].depth == 0 && n < (int)(sizeof title / sizeof title[0]))
            title[n++] = (int16_t)i;
    }
    int left = mx->left_w > 0 && n > 0 ? 1 : 0;
    int right = mx->right_n < n - left ? mx->right_n : n - left;
    int limit = mx->screen_w;   // where the right titles start
    for (int k = 0; k < right; k++)
        limit -= mx->right_w[k];
    int prog_limit = limit - mx->desks_w;   // the program's titles stop before the desktop cells
    if (left)
        place_title(out, title[0], 0, mx->left_w);
    int x = WM_BAR_LEFT;
    for (int k = left; k < n - right; k++) {
        int w = (wm_menu_chars(m->items[title[k]].label) + 2) * mx->font_w;
        if (x + w > prog_limit)
            break;   // left out: no room (provisional)
        place_title(out, title[k], x, w);
        x += w;
    }
    x = limit;
    for (int k = 0; k < right; k++) {
        place_title(out, title[n - right + k], x, mx->right_w[k]);
        x += mx->right_w[k];
    }
}

// parent's rows and columns; the position is set by the caller.
static void list_rows(const wm_menu *m, int parent, const wm_menu_metrics *mx, wm_menu_list *out)
{
    out->parent = parent;
    out->n = 0;
    int label = 0, shortcut = 0;
    int y = PAD;
    for (int i = parent + 1; i < m->n && m->items[i].depth > m->items[parent].depth; i++) {
        const wm_menu_entry *e = &m->items[i];
        if (e->parent != parent)
            continue;
        int h = (e->flags & WM_MENU_SEPARATOR) ? SEPARATOR_H : mx->row_h;
        out->item[out->n] = (int16_t)i;
        out->y[out->n] = (int16_t)y;
        out->h[out->n] = (int16_t)h;
        out->n++;
        y += h;
        int chars = wm_menu_chars(e->label);
        label = chars > label ? chars : label;
        if (e->key != 0) {
            char text[32];
            wm_menu_shortcut_text(e->mods, e->key, text, sizeof text);
            int c = wm_menu_chars(text);
            shortcut = c > shortcut ? c : shortcut;
        }
    }
    int fw = mx->font_w;
    out->label_x = 1 + fw + 4;                                  // edge, check mark column
    out->shortcut_x = out->label_x + label * fw + (shortcut > 0 ? 2 * fw : 0);
    out->arrow_x = out->shortcut_x + shortcut * fw + 2;
    out->w = out->arrow_x + fw + 4 + 1;                         // arrow column, edge
    out->r.w = (uint16_t)(out->w + mx->shadow);
    out->r.h = (uint16_t)(y + PAD + mx->shadow);
}

// Rows past the screen's bottom are cut (no scrolling; provisional).
static void cut_rows(wm_menu_list *l, const wm_menu_metrics *mx)
{
    int room = mx->screen_h - l->r.y;
    if (l->r.h <= room)
        return;
    l->r.h = (uint16_t)(room > 0 ? room : 0);
    while (l->n > 0 && l->y[l->n - 1] + l->h[l->n - 1] > room - PAD - mx->shadow)
        l->n--;
}

void wm_menu_drop_layout(const wm_menu *m, const wm_menu_titles *t, int title,
                         const wm_menu_metrics *mx, wm_menu_list *out)
{
    list_rows(m, title, mx, out);
    int x = 0;
    for (int i = 0; i < t->n; i++) {
        if (t->item[i] == title)
            x = t->x[i];
    }
    if (x + out->r.w > mx->screen_w)
        x = mx->screen_w - out->r.w;
    out->r.x = (int16_t)(x > 0 ? x : 0);
    out->r.y = (int16_t)mx->bar_h;
    cut_rows(out, mx);
}

void wm_menu_sub_layout(const wm_menu *m, const wm_menu_list *drop, int parent,
                        const wm_menu_metrics *mx, wm_menu_list *out)
{
    list_rows(m, parent, mx, out);
    int row_y = drop->r.y;
    for (int i = 0; i < drop->n; i++) {
        if (drop->item[i] == parent)
            row_y = drop->r.y + drop->y[i];
    }
    int x = drop->r.x + drop->w - 1;
    if (x + out->r.w > mx->screen_w)
        x = drop->r.x - out->r.w + 1 + mx->shadow;
    int y = row_y - PAD;
    if (y + out->r.h > mx->screen_h)
        y = mx->screen_h - out->r.h;
    out->r.x = (int16_t)(x > 0 ? x : 0);
    out->r.y = (int16_t)(y > mx->bar_h ? y : mx->bar_h);
    cut_rows(out, mx);
}

void wm_menu_popup_layout(const wm_menu *m, int x, int y, const wm_menu_metrics *mx,
                          wm_menu_list *out)
{
    list_rows(m, 0, mx, out);
    if (x + out->r.w > mx->screen_w)
        x -= out->w;                // to the left of the point
    if (y + out->r.h > mx->screen_h)
        y -= out->r.h - mx->shadow; // above it
    out->r.x = (int16_t)(x > 0 ? x : 0);
    out->r.y = (int16_t)(y > mx->bar_h ? y : mx->bar_h);
    cut_rows(out, mx);
}

// ---- Shortcuts ----------------------------------------------------------

int wm_menu_shortcut(const wm_menu *m, uint8_t mods, uint8_t hid, uint32_t ch, bool *disabled)
{
    for (int i = 0; m != NULL && i < m->n; i++) {
        const wm_menu_entry *e = &m->items[i];
        if (e->key == 0 || e->mods != (mods & MODS))
            continue;
        bool hit = is_hid(e->key) ? (e->key & 0xFF) == hid : ch != 0 && fold(e->key) == fold(ch);
        if (hit) {
            *disabled = e->disabled;
            return i;
        }
    }
    return -1;
}

static const struct {
    uint8_t hid;
    const char *name;
} hid_names[] = {
    { 0x28, "Enter" }, { 0x29, "Esc" }, { 0x2A, "Backspace" }, { 0x2B, "Tab" },
    { 0x2C, "Space" }, { 0x46, "PrtSc" }, { 0x48, "Pause" }, { 0x49, "Ins" },
    { 0x4A, "Home" }, { 0x4B, "PgUp" }, { 0x4C, "Del" }, { 0x4D, "End" },
    { 0x4E, "PgDn" }, { 0x4F, "Right" }, { 0x50, "Left" }, { 0x51, "Down" },
    { 0x52, "Up" },
};

static void put_utf8(char *buf, uint32_t ch)
{
    if (ch < 0x80) {
        buf[0] = (char)ch;
        buf[1] = '\0';
    } else if (ch < 0x800) {
        buf[0] = (char)(0xC0 | ch >> 6);
        buf[1] = (char)(0x80 | (ch & 0x3F));
        buf[2] = '\0';
    } else if (ch < 0x10000) {
        buf[0] = (char)(0xE0 | ch >> 12);
        buf[1] = (char)(0x80 | (ch >> 6 & 0x3F));
        buf[2] = (char)(0x80 | (ch & 0x3F));
        buf[3] = '\0';
    } else {
        buf[0] = (char)(0xF0 | ch >> 18);
        buf[1] = (char)(0x80 | (ch >> 12 & 0x3F));
        buf[2] = (char)(0x80 | (ch >> 6 & 0x3F));
        buf[3] = (char)(0x80 | (ch & 0x3F));
        buf[4] = '\0';
    }
}

void wm_menu_shortcut_text(uint8_t mods, uint32_t key, char *buf, size_t size)
{
    char name[16];
    if (is_hid(key)) {
        uint8_t hid = (uint8_t)key;
        snprintf(name, sizeof name, "0x%02X", hid);
        if (hid >= WM_HID_F1 && hid <= WM_HID_F12)
            snprintf(name, sizeof name, "F%d", hid - WM_HID_F1 + 1);
        for (size_t i = 0; i < sizeof hid_names / sizeof hid_names[0]; i++) {
            if (hid_names[i].hid == hid)
                snprintf(name, sizeof name, "%s", hid_names[i].name);
        }
    } else if (key == ' ') {
        snprintf(name, sizeof name, "Space");
    } else {
        put_utf8(name, fold(key));
    }
    snprintf(buf, size, "%s%s%s%s%s", (mods & WM_MOD_CTRL) ? "Ctrl+" : "",
             (mods & WM_MOD_ALT) ? "Alt+" : "", (mods & WM_MOD_SHIFT) ? "Shift+" : "",
             (mods & WM_MOD_SUPER) ? "Super+" : "", name);
}

// ---- Navigation ---------------------------------------------------------

bool wm_menu_selectable(const wm_menu *m, int item)
{
    return item >= 0 && item < m->n && !(m->items[item].flags & WM_MENU_SEPARATOR)
           && !m->items[item].disabled;
}

// Where a point is.
typedef struct {
    int title;                     // a title's item, under the pointer in the bar
    bool bar;                      // in the bar (a title or not)
    int drop_row, sub_row;         // the row's item, -1: none (or not in that list)
    bool in_drop, in_sub;          // in the list's window
} place;

static bool inside(wm_rect r, int x, int y)
{
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

static int row_at(const wm_menu_list *l, int x, int y)
{
    if (!inside(l->r, x, y) || x >= l->r.x + l->w)
        return -1;
    int ly = y - l->r.y;
    for (int i = 0; i < l->n; i++) {
        if (ly >= l->y[i] && ly < l->y[i] + l->h[i])
            return l->item[i];
    }
    return -1;
}

// The open lists' layouts (sub->parent -1 when no submenu is open).
static void open_lists(const wm_menu_state *s, const wm_menu *m, const wm_menu_metrics *mx,
                       const wm_menu_titles *t, wm_menu_list *drop, wm_menu_list *sub)
{
    drop->parent = sub->parent = -1;
    if (s->title < 0)
        return;
    if (s->popup)
        wm_menu_popup_layout(m, s->x, s->y, mx, drop);
    else
        wm_menu_drop_layout(m, t, s->title, mx, drop);
    if (s->sub >= 0)
        wm_menu_sub_layout(m, drop, s->sub, mx, sub);
}

static place locate(const wm_menu_state *s, const wm_menu *m, const wm_menu_metrics *mx,
                    int x, int y)
{
    static wm_menu_titles t;
    static wm_menu_list drop, sub;
    wm_menu_bar_layout(m, mx, &t);
    open_lists(s, m, mx, &t, &drop, &sub);
    place p = { .title = -1, .drop_row = -1, .sub_row = -1 };
    if (sub.parent >= 0 && inside(sub.r, x, y)) {
        p.in_sub = true;
        p.sub_row = row_at(&sub, x, y);
    } else if (drop.parent >= 0 && inside(drop.r, x, y)) {
        p.in_drop = true;
        p.drop_row = row_at(&drop, x, y);
    } else if (!s->popup && y >= 0 && y < mx->bar_h && x >= 0 && x < mx->screen_w) {
        p.bar = true;
        for (int i = 0; i < t.n; i++) {
            if (x >= t.x[i] && x < t.x[i] + t.w[i])
                p.title = t.item[i];
        }
    }
    return p;
}

static wm_menu_out close_all(wm_menu_state *s)
{
    *s = WM_MENU_CLOSED;
    return (wm_menu_out){ .pick = -1, .closed = true };
}

static wm_menu_out pick(wm_menu_state *s, int item)
{
    wm_menu_out o = close_all(s);
    o.pick = item;
    return o;
}

static void open_title(wm_menu_state *s, int title)
{
    s->title = title;
    s->item = s->sub = s->sub_item = -1;
}

// The pointer over a drop-down row: a selectable row is highlighted (a
// parent opens its submenu at once); another row closes an open submenu.
// -1 (the list's edge) changes nothing.
static void hover_drop(wm_menu_state *s, const wm_menu *m, int row)
{
    if (row < 0)
        return;
    if (row == s->sub) {
        s->item = row;
        s->sub_item = -1;
        return;
    }
    s->sub = s->sub_item = -1;
    s->item = wm_menu_selectable(m, row) ? row : -1;
    if (s->item >= 0 && m->items[row].has_children)
        s->sub = row;
}

wm_menu_out wm_menu_pointer(wm_menu_state *s, const wm_menu *m, const wm_menu_metrics *mx,
                            wm_menu_pointer_kind kind, int x, int y)
{
    wm_menu_out none = { .pick = -1 };
    if (m == NULL)
        return s->title >= 0 ? close_all(s) : none;
    place p = locate(s, m, mx, x, y);
    bool open = s->title >= 0;
    // A popup menu opened by a press: its release near the point picks nothing.
    bool near = abs(x - s->x) <= WM_MENU_POPUP_SLOP && abs(y - s->y) <= WM_MENU_POPUP_SLOP;
    bool opening_release = s->fresh && near && kind == WM_MENU_RELEASE;
    if (kind == WM_MENU_PRESS || !near)
        s->fresh = false;
    switch (kind) {
    case WM_MENU_PRESS:
        if (p.title >= 0) {
            if (open && s->title == p.title)
                return close_all(s);
            open_title(s, p.title);
            s->held = true;
            return none;
        }
        if (!open)
            return none;
        if (p.in_drop || p.in_sub) {
            s->held = true;
            if (p.in_drop)
                hover_drop(s, m, p.drop_row);
            else
                s->sub_item = wm_menu_selectable(m, p.sub_row) ? p.sub_row : -1;
            return none;
        }
        {
            wm_menu_out o = close_all(s);
            o.swallow = !p.bar;
            return o;
        }
    case WM_MENU_RELEASE:
        s->held = false;
        if (!open || opening_release) {
            s->fresh = false;
            return none;
        }
        if (p.in_sub && wm_menu_selectable(m, p.sub_row))
            return pick(s, p.sub_row);
        if (p.in_drop && wm_menu_selectable(m, p.drop_row) && !m->items[p.drop_row].has_children)
            return pick(s, p.drop_row);
        return none;   // a title (click, then click), nothing, disabled, a separator
    case WM_MENU_MOTION:
        if (!open)
            return none;
        if (p.title >= 0 && p.title != s->title) {
            open_title(s, p.title);
        } else if (p.in_drop) {
            hover_drop(s, m, p.drop_row);
        } else if (p.in_sub) {
            s->sub_item = wm_menu_selectable(m, p.sub_row) ? p.sub_row : -1;
        } else if (!p.bar) {
            if (s->sub >= 0)
                s->sub_item = -1;
            else
                s->item = -1;
        }
        return none;
    }
    return none;
}

// The next selectable child of parent from item, by step (+1 down, -1 up),
// wrapping; item itself when none is.
static int step(const wm_menu *m, int parent, int item, int dir)
{
    int16_t kids[WM_MENU_ITEMS_MAX];
    int n = 0, at = -1;
    for (int i = parent + 1; i < m->n && m->items[i].depth > m->items[parent].depth; i++) {
        if (m->items[i].parent == parent) {
            if (i == item)
                at = n;
            kids[n++] = (int16_t)i;
        }
    }
    if (n == 0)
        return item;
    if (at < 0)
        at = dir > 0 ? n - 1 : 0;   // from nothing: Down gives the first, Up the last
    for (int k = 1; k <= n; k++) {
        int i = kids[((at + dir * k) % n + n) % n];
        if (wm_menu_selectable(m, i))
            return i;
    }
    return item;
}

static int first(const wm_menu *m, int parent)
{
    return step(m, parent, -1, +1);
}

// The title dir steps away from the open one, among those in the bar.
static int next_title(const wm_menu_state *s, const wm_menu *m, const wm_menu_metrics *mx,
                      int dir)
{
    wm_menu_titles t;
    wm_menu_bar_layout(m, mx, &t);
    for (int i = 0; i < t.n; i++) {
        if (t.item[i] == s->title)
            return t.item[((i + dir) % t.n + t.n) % t.n];
    }
    return t.n > 0 ? t.item[0] : -1;
}

static void key_title(wm_menu_state *s, const wm_menu *m, int title)
{
    open_title(s, title);
    s->item = first(m, title);
    if (!wm_menu_selectable(m, s->item))
        s->item = -1;
}

void wm_menu_open_title_keys(wm_menu_state *s, const wm_menu *m, int title)
{
    key_title(s, m, title);
}

void wm_menu_open_popup(wm_menu_state *s, int x, int y)
{
    *s = WM_MENU_CLOSED;
    s->title = 0;
    s->popup = s->fresh = true;
    s->x = (int16_t)x;
    s->y = (int16_t)y;
}

bool wm_menu_open_keys(wm_menu_state *s, const wm_menu *m, const wm_menu_metrics *mx)
{
    wm_menu_titles t;
    wm_menu_bar_layout(m, mx, &t);
    if (m == NULL || t.n == 0)
        return false;
    key_title(s, m, t.item[0]);
    return true;
}

wm_menu_out wm_menu_key(wm_menu_state *s, const wm_menu *m, const wm_menu_metrics *mx,
                        uint8_t hid)
{
    wm_menu_out none = { .pick = -1 };
    if (s->title < 0)
        return none;
    if (m == NULL)
        return close_all(s);
    bool in_sub = s->sub >= 0 && s->sub_item >= 0;
    switch (hid) {
    case WM_HID_ESC:
    case WM_HID_F10:
        if (s->popup && hid == WM_HID_ESC && s->sub >= 0) {   // back to the top level
            s->item = s->sub;
            s->sub = s->sub_item = -1;
            return none;
        }
        return close_all(s);
    case WM_HID_LEFT:
        if (in_sub) {
            s->item = s->sub;
            s->sub = s->sub_item = -1;
        } else if (!s->popup) {
            key_title(s, m, next_title(s, m, mx, -1));
        }
        return none;
    case WM_HID_RIGHT:
        if (s->sub >= 0 && !in_sub) {
            s->sub_item = first(m, s->sub);
        } else if (!in_sub && wm_menu_selectable(m, s->item) && m->items[s->item].has_children) {
            s->sub = s->item;
            s->sub_item = first(m, s->sub);
        } else if (!s->popup) {
            key_title(s, m, next_title(s, m, mx, +1));
        }
        if (s->sub >= 0 && !wm_menu_selectable(m, s->sub_item))
            s->sub_item = -1;
        return none;
    case WM_HID_UP:
    case WM_HID_DOWN: {
        int dir = hid == WM_HID_DOWN ? +1 : -1;
        if (in_sub) {
            s->sub_item = step(m, s->sub, s->sub_item, dir);
        } else {
            int to = step(m, s->title, s->item, dir);
            if (wm_menu_selectable(m, to) && to != s->item) {
                s->item = to;
                s->sub = s->sub_item = -1;
            }
        }
        return none;
    }
    case WM_HID_ENTER:
    case WM_HID_KP_ENTER:
        if (in_sub)
            return pick(s, s->sub_item);
        if (!wm_menu_selectable(m, s->item))
            return none;
        if (m->items[s->item].has_children) {
            s->sub = s->item;
            s->sub_item = first(m, s->sub);
            if (!wm_menu_selectable(m, s->sub_item))
                s->sub_item = -1;
            return none;
        }
        return pick(s, s->item);
    default:
        return none;
    }
}
