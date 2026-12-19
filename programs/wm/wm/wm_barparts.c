// The bar's own titles (wm.h; tasks 9.1.2, 9.1.3): the Start menu (an Ace of
// Clubs card image at the bar's left), the Windows icon (every normal
// window, top first), the Wi-Fi icon, the volume icon and the clock (flush right). Each is a
// small menu of the WM's that wm_menubar.c joins with the focused window's
// menus; the Wi-Fi drop-down is info (disabled lines), the clock's a calendar
// (wm_calview.c) and the volume's a slider (wm_volview.c). The
// texts come from wm_status.c.
#include "wm.h"

#include <ace/audio.h>
#include <ace/config.h>
#include <ace/wifi.h>
#include "wm_desks.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "wm_volume.h"

#define ICON_W 12
#define ICON_H 14
#define FAN_W 13
#define FAN_H 9
#define WINS_W 11
#define WINS_H 9
#define PAD 6                          // around the right titles' icon and text
#define WIFI_POLL_MS 2000              // provisional
#define VOL_W 13
#define VOL_H 9
#define VOL_POLL_MS 2000              // provisional
#define RED 8                          // the line across the Wi-Fi icon when not connected

static wm_menu *menus[PARTS];
static int icon_slot = -1;
static ace_wifi_status_t wifi;
static long wifi_next;                 // when to poll it again (wm_now_ms)
static long vol_next;                  // when to poll the volume again (wm_now_ms)
static int wins_shown;                 // the window count the bar's Windows icon shows
static int vol_icon = -1;              // what the bar icon shows (vol_icon_of)
static char clock_format[64] = WM_CLOCK_FORMAT;
static char clock_now[48];             // the bar's clock text

// The Ace of Clubs card: '#' black, '-' white, '.' transparent.
static const char *const ace_icon[ICON_H] = {
    ".##########.",
    "#----------#",
    "#----##----#",
    "#---####---#",
    "#---####---#",
    "#-##-##-##-#",
    "#-########-#",
    "#-########-#",
    "#-##-##-##-#",
    "#----##----#",
    "#---####---#",
    "#----------#",
    "#----------#",
    ".##########.",
};

// The Wi-Fi fan, drawn in the bar's text color.
static const char *const fan[FAN_H] = {
    "...#######...",
    ".##.......##.",
    "#...#####...#",
    "..##.....##..",
    ".#...###...#.",
    "...##...##...",
    ".....###.....",
    ".............",
    "......#......",
};

wm_menu *parts_menu_of(const wm_menu_item *items, int n, const char *what)
{
    static uint8_t buf[WM_MENU_ITEMS_MAX * (WM_MENU_ITEM_FIXED + WM_MENU_LABEL_MAX + 1)];
    int len = wm_menu_encode(items, (size_t)n, buf, sizeof buf);
    wm_menu *m = NULL;
    char why[96] = "too long";
    if (len < 0 || wm_menu_parse(buf, (size_t)len, (uint16_t)n, &m, why, sizeof why) != 0) {
        wm_log("%s: %s; left out", what, why);
        return NULL;
    }
    return m;
}

// An info drop-down: a title and disabled lines.
static wm_menu *info_menu(const char *title, const char *const lines[], int n)
{
    wm_menu_item items[1 + WM_WIFI_LINES];
    items[0] = (wm_menu_item){ .depth = 0, .label = title };
    for (int i = 0; i < n && i < WM_WIFI_LINES; i++)
        items[1 + i] = (wm_menu_item){ .depth = 1, .flags = WM_MENU_DISABLED, .label = lines[i] };
    return parts_menu_of(items, 1 + (n < WM_WIFI_LINES ? n : WM_WIFI_LINES), title);
}

// The Windows icon: two stacked windows, drawn in the bar's text color.
static const char *const wins_icon[WINS_H] = {
    "..#########",
    "..#########",
    "..#.......#",
    "#########.#",
    "#########.#",
    "#.......#.#",
    "#.......###",
    "#.......#..",
    "#########..",
};

// ---- The window list ----------------------------------------------------------

#define WINS_GAP 3                     // between the icon and its count
#define WINS_DIGITS 2                  // room for the count: 99 is more than there'll be

// The windows the list holds (the ones windows_menu() lists).
static int window_count(void)
{
    int n = 0;
    for (int i = 0; i < WM_WINDOWS_MAX; i++) {
        const win_t *w = &wm_windows[i];
        n += w->used && !w->popup && w->owner_id == 0;
    }
    return n < 99 ? n : 99;
}

bool parts_windows_stale(void)
{
    return window_count() != wins_shown;
}

// Normal windows by stacking, top first (provisional: the Mac's Window menu).
static bool above(const win_t *a, const win_t *b)
{
    return a->stamp > b->stamp;
}

// Every normal window by title (item id: the window's), the focused one
// checked, minimized ones in brackets; "No windows" when there are none.
// Owned dialogs are left out: their root window stands for them (checked
// when one of them has the focus).
static wm_menu *windows_menu(void)
{
    static const win_t *order[WM_WINDOWS_MAX];
    static char labels[WM_WINDOWS_MAX][WM_MENU_LABEL_MAX + 1];
    static wm_menu_item items[1 + WM_DESK_MENU_MAX(WM_WINDOWS_MAX)];
    int n = 0;
    for (int i = 0; i < WM_WINDOWS_MAX; i++) {
        const win_t *w = &wm_windows[i];
        if (!w->used || w->popup || w->owner_id != 0)
            continue;
        int j = n++;
        for (; j > 0 && above(w, order[j - 1]); j--)   // insertion sort: a few dozen at most
            order[j] = order[j - 1];
        order[j] = w;
    }
    win_t *f = wm_focus != 0 ? win_find(wm_focus) : NULL;
    uint16_t focused = f != NULL ? win_root(f)->id : 0;
    static uint8_t desk[WM_WINDOWS_MAX];
    static uint16_t id[WM_WINDOWS_MAX];
    static const char *label[WM_WINDOWS_MAX];
    static bool checked[WM_WINDOWS_MAX];
    int focus_desk = -1;
    for (int i = 0; i < n; i++) {
        win_label(order[i], labels[i], sizeof labels[i]);
        desk[i] = order[i]->desk;
        id[i] = order[i]->id;
        label[i] = labels[i];
        checked[i] = order[i]->id == focused;
        if (checked[i])
            focus_desk = order[i]->desk;
    }
    items[0] = (wm_menu_item){ .depth = 0, .label = "Windows" };
    int k = 1 + wm_desk_menu_items(desk, id, label, checked, n, focus_desk, items + 1);
    return parts_menu_of(items, k, "Windows");
}

// ---- The clock ---------------------------------------------------------------

// The bar's text now; true when it changed.
static bool clock_update(void)
{
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    char text[sizeof clock_now];
    wm_clock_text(t, &tm, clock_format, text, sizeof text);
    if (strcmp(text, clock_now) == 0)
        return false;
    strcpy(clock_now, text);
    return true;
}

static wm_menu *clock_menu(void)
{
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    char date[WM_MENU_LABEL_MAX + 1];
    if (!wm_clock_is_set(t)) {
        const char *lines[] = { "The clock is not set" };
        return info_menu("Clock", lines, 1);
    }
    // The calendar (wm_calview.c) is drawn in place of this list, which only
    // gives the clock its title in the bar's menu: one disabled line stands in.
    strftime(date, sizeof date, "%A, %d %B %Y", &tm);
    const char *lines[] = { date };
    return info_menu("Clock", lines, 1);
}

// ---- Wi-Fi ----------------------------------------------------------------

static void wifi_poll(void)
{
    if (ace_wifi_status(&wifi) != 0) {
        memset(&wifi, 0, sizeof wifi);
        wifi.state = ACE_WIFI_OFF;
        snprintf(wifi.last_error, sizeof wifi.last_error, "no Wi-Fi");
    }
    wifi_next = wm_now_ms() + WIFI_POLL_MS;
}

static wm_menu *wifi_menu(void)
{
    char lines[WM_WIFI_LINES][WM_WIFI_LINE_MAX];
    wm_menu_item items[WM_WIFI_ITEMS];
    int n = wm_wifi_items(&wifi, lines, items, WM_WIFI_ITEMS);
    return parts_menu_of(items, n, "Wi-Fi");
}


// ---- Volume ----------------------------------------------------------------

// The speaker silhouette, its waves (one bitmap each) and the headphones.
static const char *const spk_icon[VOL_H] = {
    "....#........", "...##........", "#####........", "#####........", "#####........",
    "#####........", "#####........", "...##........", "....#........",
};
static const char *const wave_icon[3][VOL_H] = {
    { ".............", ".............", ".............", ".......#.....", "........#....",
      ".......#.....", ".............", ".............", "............." },
    { ".............", ".............", ".........#...", "..........#..", "..........#..",
      "..........#..", ".........#...", ".............", "............." },
    { ".............", "...........#.", "............#", "............#", "............#",
      "............#", "............#", "...........#.", "............." },
};
static const char *const cross_icon[VOL_H] = {
    ".............", ".............", "........#...#", ".........#.#.", "..........#..",
    ".........#.#.", "........#...#", ".............", ".............",
};
static const char *const head_icon[VOL_H] = {
    "...#######...", "..#.......#..", ".#.........#.", ".#.........#.", "###.......###",
    "###.......###", "###.......###", "###.......###", ".............",
};

enum { ICON_WAVES0, ICON_WAVES1, ICON_WAVES2, ICON_WAVES3, ICON_MUTED, ICON_HEAD };

// What the bar's volume icon shows for the audio state now.
static int vol_icon_of(void)
{
    int v = ace_audio_volume();
    int speaker = v < 0 ? -1 : ace_audio_speaker();
    if (v < 0 || speaker < 0)
        return ICON_MUTED;   // ENODEV: no audio
    if (!speaker)
        return ICON_HEAD;
    return v == 0 ? ICON_MUTED : wm_vol_waves(v);
}

// Poll the audio state; true when the icon changes.
static bool vol_poll(void)
{
    int now = vol_icon_of();
    vol_next = wm_now_ms() + VOL_POLL_MS;
    bool changed = now != vol_icon;
    vol_icon = now;
    return changed;
}

bool parts_volume_poll(void)
{
    return vol_poll();
}

// A placeholder, like the clock's: wm_volview.c's popup is drawn in its place.
static wm_menu *volume_menu(void)
{
    const char *lines[] = { "Volume" };
    return info_menu("Volume", lines, 1);
}

// ---- The parts ---------------------------------------------------------------

static void upload_icon(void)
{
    if (icon_slot < 0)
        icon_slot = wm_slot_alloc(&wm_images, WM_SELF);
    if (icon_slot < 0) {
        wm_log("no image slot for the Start menu's card");
        return;
    }
    static const uint8_t header[9] = { 'F', 'B', 1, ICON_W, 0, ICON_H, 0, 1, 0 };   // 1: transparent
    uint8_t file[sizeof header + ICON_W * ICON_H / 2];
    memcpy(file, header, sizeof header);
    uint8_t *p = file + sizeof header;
    for (int y = 0; y < ICON_H; y++) {
        for (int x = 0; x < ICON_W; x += 2) {
            uint8_t px[2];
            for (int k = 0; k < 2; k++) {
                char ch = ace_icon[y][x + k];
                px[k] = ch == '#' ? 0 : ch == '-' ? 15 : 1;
            }
            *p++ = (uint8_t)(px[0] << 4 | px[1]);
        }
    }
    uint8_t cmd[16 + sizeof file];
    int k = fc_delete_image(cmd, sizeof cmd, (uint16_t)icon_slot);
    k += fc_upload_image(cmd + k, sizeof cmd - (size_t)k, (uint16_t)icon_slot, file,
                         (uint32_t)sizeof file);
    wm_card_write(cmd, (size_t)k);
}

void parts_setup(void)
{
    upload_icon();
    char format[sizeof clock_format];
    if (ace_config_get("wm", "clock_format", "", format, sizeof format) != 0 || format[0] == '\0')
        snprintf(format, sizeof format, "%s", WM_CLOCK_FORMAT);
    strcpy(clock_format, format);
    clock_now[0] = '\0';
    clock_update();
    for (int part = 0; part < PARTS; part++)
        parts_refresh(part);
}

const wm_menu *parts_menu(int part)
{
    return part >= 0 && part < PARTS ? menus[part] : NULL;
}

void parts_refresh(int part)
{
    wm_menu *m;
    switch (part) {
    case PART_START:
        m = start_menu_read();
        break;
    case PART_WINDOWS:
        m = windows_menu();
        break;
    case PART_WIFI:
        wifi_poll();
        m = wifi_menu();
        break;
    case PART_VOLUME:
        vol_poll();
        m = volume_menu();
        break;
    case PART_CLOCK:
        m = clock_menu();
        break;
    default:
        return;
    }
    wm_menu_free(menus[part]);
    menus[part] = m;
}

int parts_title_w(int part)
{
    switch (part) {
    case PART_START:
        return WM_BAR_LEFT;
    case PART_WINDOWS:
        return WINS_W + WINS_GAP + WINS_DIGITS * wm_font_w(wm_theme_now.font) + 2 * PAD;
    case PART_WIFI:
        return FAN_W + 2 * PAD;
    case PART_VOLUME:
        return VOL_W + 2 * PAD;
    case PART_CLOCK:
        return wm_menu_chars(clock_now) * wm_font_w(wm_theme_now.font) + 2 * PAD;
    }
    return 0;
}

// ---- The desktop cells ---------------------------------------------------------

static int desk_cell_w(void)
{
    return wm_font_w(wm_theme_now.font) + 2 * PAD;
}

int parts_desks_w(void)
{
    return WM_DESKS * desk_cell_w();
}

int parts_desk_at(int dx)
{
    int n = dx < 0 ? -1 : dx / desk_cell_w();
    return n >= 0 && n < WM_DESKS ? n : -1;
}

// The current desktop is drawn as an open title is, the others as closed ones.
void parts_draw_desks(wm_cmd *c, int x, int h, const wm_bar_colors *bc)
{
    const wm_theme *t = &wm_theme_now;
    int w = desk_cell_w();
    for (int d = 0; d < WM_DESKS; d++) {
        bool cur = d == desk_now();
        int cx = x + d * w;
        if (cur)
            WM_CMD(*c, fc_rect, (int16_t)cx, 1, (uint16_t)w, (uint16_t)(h - 2), bc->lit, true);
        char digit[2] = { (char)('1' + d), 0 };
        WM_CMD(*c, fc_text, (int16_t)(cx + PAD), 2, t->font, cur ? bc->lit_text : bc->text,
               FC_TRANSPARENT, digit, 1);
    }
}

// A bitmap ('#': a pixel), row by row in runs of pixels.
static void draw_bitmap(wm_cmd *c, const char *const rows[], int w, int h, int x0, int y0,
                        uint8_t color)
{
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            if (rows[y][x] != '#')
                continue;
            int end = x;
            while (end + 1 < w && rows[y][end + 1] == '#')
                end++;
            WM_CMD(*c, fc_line, (int16_t)(x0 + x), (int16_t)(y0 + y), (int16_t)(x0 + end),
                   (int16_t)(y0 + y), color);
            x = end;
        }
    }
}

static void draw_fan(wm_cmd *c, int x0, int y0, uint8_t color)
{
    draw_bitmap(c, fan, FAN_W, FAN_H, x0, y0, color);
    if (wifi.state != ACE_WIFI_CONNECTED)
        WM_CMD(*c, fc_line, (int16_t)x0, (int16_t)(y0 + FAN_H - 1), (int16_t)(x0 + FAN_W - 1),
               (int16_t)y0, RED);
}

static void draw_volume(wm_cmd *c, int x0, int y0, uint8_t color)
{
    if (vol_icon == ICON_HEAD) {
        draw_bitmap(c, head_icon, VOL_W, VOL_H, x0, y0, color);
        return;
    }
    draw_bitmap(c, spk_icon, VOL_W, VOL_H, x0, y0, color);
    if (vol_icon == ICON_MUTED) {
        draw_bitmap(c, cross_icon, VOL_W, VOL_H, x0, y0, RED);
        return;
    }
    for (int k = 0; k < vol_icon - ICON_WAVES0; k++)
        draw_bitmap(c, wave_icon[k], VOL_W, VOL_H, x0, y0, color);
}

void parts_draw_title(wm_cmd *c, int part, int x, int w, int h, bool open, const wm_bar_colors *bc)
{
    const wm_theme *t = &wm_theme_now;
    if (open)
        WM_CMD(*c, fc_rect, (int16_t)x, 1, (uint16_t)w, (uint16_t)(h - 2), bc->lit, true);
    uint8_t color = open ? bc->lit_text : bc->text;
    switch (part) {
    case PART_START:
        if (icon_slot >= 0)
            WM_CMD(*c, fc_image, (int16_t)(x + (w - ICON_W) / 2), (int16_t)((h - ICON_H) / 2),
                   (uint16_t)icon_slot);
        break;
    case PART_WINDOWS:
        draw_bitmap(c, wins_icon, WINS_W, WINS_H, x + PAD, (h - WINS_H) / 2, color);
        wins_shown = window_count();
        if (wins_shown > 0) {
            char n[4];
            snprintf(n, sizeof n, "%d", wins_shown);
            WM_CMD(*c, fc_text, (int16_t)(x + PAD + WINS_W + WINS_GAP), 2, t->font, color,
                   FC_TRANSPARENT, n, (uint16_t)strlen(n));
        }
        break;
    case PART_WIFI:
        draw_fan(c, x + PAD, (h - FAN_H) / 2, color);
        break;
    case PART_VOLUME:
        draw_volume(c, x + PAD, (h - VOL_H) / 2, color);
        break;
    case PART_CLOCK:
        WM_CMD(*c, fc_text, (int16_t)(x + PAD), 2, t->font, color, FC_TRANSPARENT, clock_now,
               (uint16_t)strlen(clock_now));
        break;
    }
}

void parts_pick(int part, uint16_t id)
{
    if (part == PART_START) {
        start_pick(id);
    } else if (part == PART_WINDOWS) {
        if (id >= WM_DESK_MOVE_ID && id < WM_DESK_MOVE_ID + WM_DESKS) {
            win_t *f = wm_focus != 0 ? win_find(wm_focus) : NULL;
            if (f != NULL)
                desk_move(f, id - WM_DESK_MOVE_ID);
            return;
        }
        win_t *w = win_find(id);
        if (w != NULL && !w->popup)   // gone meanwhile: nothing
            win_activate(w);
    } else if (part == PART_WIFI && id == WM_WIFI_CONFIGURE) {
        start_open_app(WM_WIFI_APP);
    }
}

// ---- Time --------------------------------------------------------------------

int parts_timeout(void)
{
    struct timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    long clock_ms = wm_clock_next_ms(now.tv_sec, now.tv_nsec / 1000000L, clock_format);
    long wifi_ms = wifi_next - wm_now_ms();
    long vol_ms = vol_next - wm_now_ms();
    long ms = clock_ms < wifi_ms ? clock_ms : wifi_ms;
    ms = vol_ms < ms ? vol_ms : ms;
    return ms > 0 ? (int)ms : 0;
}

// What of the status counts as a change (not the signal: it moves all the time).
static bool same_wifi(const ace_wifi_status_t *a, const ace_wifi_status_t *b)
{
    return a->state == b->state && a->ip == b->ip && strcmp(a->ssid, b->ssid) == 0
           && strcmp(a->last_error, b->last_error) == 0;
}

bool parts_tick(bool *wifi_changed)
{
    bool redraw = clock_update();
    *wifi_changed = false;
    if (wm_now_ms() >= wifi_next) {
        ace_wifi_status_t before = wifi;
        wifi_poll();
        *wifi_changed = !same_wifi(&before, &wifi);
        redraw |= (before.state == ACE_WIFI_CONNECTED) != (wifi.state == ACE_WIFI_CONNECTED);
        if (*wifi_changed)
            wm_debug("Wi-Fi: state %d, \"%s\"", wifi.state, wifi.last_error);
    }
    if (wm_now_ms() >= vol_next)
        redraw |= vol_poll();
    return redraw;
}
