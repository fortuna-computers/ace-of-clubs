// wmdemo: a by-eye check of the window manager (tasks 9.0.3, 9.1.1, 9.1.3).
// Start `wm &` first. Three windows show the last key or mouse event they got and an
// uploaded image; a right click opens a small menu (a popup) that a click
// outside closes; the close box closes a window, and the program ends with
// the last one. After kshell the image is uploaded again (LOST). The first
// window has menus in the WM's bar (File, Edit, Help: a submenu, separators,
// disabled and checked items, shortcuts); the second has none, so the bar
// changes with the focus. Each pick is printed; File > Quit (Ctrl+Q) ends it.
// The first window's Window menu minimizes it and maximizes (or restores)
// it through WINDOW_STATE; the third is fixed (no resizing, no maximize).
// Every state change (STATE) is printed.
// wmdemo slow: mouse motion on, and 5 s of sleep after each event, to see
// the WM merge motion instead of dropping a busy client.
#include <errno.h>
#include <fortuna_client.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <wm_client.h>

WM_GUI_PROGRAM();

#define WINDOWS 3
#define MENU_ITEMS 3
#define MENU_W 90
#define LINE_H 16

typedef struct {
    int id;
    wm_rect r;              // client part on screen
    bool focused;
    uint8_t state;          // WM_STATE_*
    char last[64];
} demo_win;

static demo_win wins[WINDOWS];
static int menu = -1;          // the popup, while open
static int menu_owner;         // the window it was opened from
static int image = -1;
static uint8_t fvb[9 + 8 * 16] = { 'F', 'B', 1, 16, 0, 16, 0, 255, 0 };

// The first window's menus. Auto-save's check mark follows its state: the
// whole set is sent again when it changes.
enum { ID_NEW = 1, ID_OPEN, ID_RECENT1, ID_RECENT2, ID_RECENT3, ID_SAVE, ID_SAVE_AS, ID_AUTO_SAVE,
       ID_QUIT, ID_UNDO, ID_CUT, ID_COPY, ID_PASTE, ID_MINIMIZE, ID_MAXIMIZE, ID_ABOUT };
static bool auto_save = true;
static const char *const names[] = {
    [ID_NEW] = "New", [ID_OPEN] = "Open…", [ID_RECENT1] = "notes.txt",
    [ID_RECENT2] = "todo.lua", [ID_RECENT3] = "readme.md", [ID_SAVE] = "Save",
    [ID_SAVE_AS] = "Save As…", [ID_AUTO_SAVE] = "Auto-save", [ID_QUIT] = "Quit",
    [ID_UNDO] = "Undo", [ID_CUT] = "Cut", [ID_COPY] = "Copy", [ID_PASTE] = "Paste",
    [ID_MINIMIZE] = "Minimize", [ID_MAXIMIZE] = "Maximize", [ID_ABOUT] = "About",
};

static void send_menus(int win)
{
    const wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "File" },
        { 1, 0, ID_NEW, WM_MOD_CTRL, 'n', names[ID_NEW] },
        { 1, 0, ID_OPEN, WM_MOD_CTRL, 'o', names[ID_OPEN] },
        { 1, 0, 0, 0, 0, "Open Recent" },
        { 2, 0, ID_RECENT1, 0, 0, names[ID_RECENT1] },
        { 2, 0, ID_RECENT2, 0, 0, names[ID_RECENT2] },
        { 2, 0, ID_RECENT3, 0, 0, names[ID_RECENT3] },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, "" },
        { 1, 0, ID_SAVE, WM_MOD_CTRL, 's', names[ID_SAVE] },
        { 1, WM_MENU_DISABLED, ID_SAVE_AS, 0, 0, names[ID_SAVE_AS] },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, "" },
        { 1, auto_save ? WM_MENU_CHECKED : 0, ID_AUTO_SAVE, 0, 0, names[ID_AUTO_SAVE] },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, "" },
        { 1, 0, ID_QUIT, WM_MOD_CTRL, 'q', names[ID_QUIT] },
        { 0, 0, 0, 0, 0, "Edit" },
        { 1, WM_MENU_DISABLED, ID_UNDO, WM_MOD_CTRL, 'z', names[ID_UNDO] },
        { 1, 0, ID_CUT, 0, 0, names[ID_CUT] },
        { 1, 0, ID_COPY, 0, 0, names[ID_COPY] },
        { 1, 0, ID_PASTE, 0, 0, names[ID_PASTE] },
        { 0, 0, 0, 0, 0, "Window" },
        { 1, 0, ID_MINIMIZE, WM_MOD_CTRL, 'm', names[ID_MINIMIZE] },
        { 1, wins[0].state == WM_STATE_MAXIMIZED ? WM_MENU_CHECKED : 0, ID_MAXIMIZE, 0, 0,
          names[ID_MAXIMIZE] },
        { 0, 0, 0, 0, 0, "Help" },
        { 1, 0, ID_ABOUT, 0, 0, names[ID_ABOUT] },
    };
    if (wm_menu_set((uint16_t)win, items, sizeof items / sizeof items[0]) < 0)
        fprintf(stderr, "wmdemo: menus: %s\n", strerror(errno));
}

static demo_win *find(int id)
{
    for (int i = 0; i < WINDOWS; i++) {
        if (wins[i].id == id && id > 0)
            return &wins[i];
    }
    return NULL;
}

typedef struct {
    uint8_t b[1024];
    size_t n;
} cmd_t;

#define ADD(c, fn, ...) do {                                                    \
        int k_ = fn((c).b + (c).n, sizeof (c).b - (c).n __VA_OPT__(,) __VA_ARGS__); \
        if (k_ > 0)                                                             \
            (c).n += (size_t)k_;                                                \
    } while (0)

static void text(cmd_t *c, int x, int y, uint8_t fg, const char *s)
{
    ADD(*c, fc_text, (int16_t)x, (int16_t)y, FC_FONT_FORTUNA, fg, FC_TRANSPARENT, s,
        (uint16_t)strlen(s));
}

static void redraw(demo_win *w)
{
    cmd_t c = { 0 };
    ADD(c, fc_clear, w->focused ? 7 : 8);
    text(&c, 4, 4, 0, w->focused ? "focused: type, click, drag" : "click to focus");
    text(&c, 4, 4 + LINE_H, 1, w->last);
    text(&c, 4, 4 + 2 * LINE_H, 0, "right click: menu");
    if (image >= 0)
        ADD(c, fc_image, 4, (int16_t)(4 + 3 * LINE_H), (uint16_t)image);
    wm_draw(w->id, c.b, c.n);
}

static void redraw_menu(void)
{
    cmd_t c = { 0 };
    ADD(c, fc_clear, 15);
    ADD(c, fc_rect, 0, 0, MENU_W, MENU_ITEMS * LINE_H, 0, false);
    for (int i = 0; i < MENU_ITEMS; i++) {
        char s[16];
        snprintf(s, sizeof s, "item %d", i + 1);
        text(&c, 4, i * LINE_H + 1, 0, s);
    }
    wm_draw(menu, c.b, c.n);
}

static void upload_image(void)
{
    if (image < 0)
        image = wm_image_alloc();
    if (image >= 0 && wm_upload(image, fvb, sizeof fvb) < 0)
        fprintf(stderr, "wmdemo: upload: %s\n", strerror(errno));
}

static void close_menu(void)
{
    if (menu > 0)
        wm_window_destroy(menu);
    menu = -1;
}

static void open_menu(demo_win *w, int x, int y)
{
    close_menu();
    wm_window_spec s = { .x = w->r.x + x, .y = w->r.y + y, .w = MENU_W,
                         .h = MENU_ITEMS * LINE_H, .background = 15, .popup = true };
    menu = wm_window_create(&s);
    menu_owner = w->id;
}

static void card(const FcEvent *ev)
{
    if (ev->window == menu && menu > 0) {
        if (ev->type == FC_EV_EXPOSE && ev->expose.count == 0)
            redraw_menu();
        if (ev->type == FC_EV_MOUSE_BUTTON && !ev->pressed) {
            demo_win *w = find(menu_owner);
            if (w != NULL) {
                snprintf(w->last, sizeof w->last, "menu: item %d", ev->mouse_button.y / LINE_H + 1);
                redraw(w);
            }
            close_menu();
        }
        return;
    }
    demo_win *w = find(ev->window);
    if (w == NULL)
        return;
    switch (ev->type) {
    case FC_EV_EXPOSE:
        if (ev->expose.count == 0)
            redraw(w);
        return;
    case FC_EV_KEYBOARD:
        if (ev->key.ch >= 0x20 && ev->key.ch < 0x7F)
            snprintf(w->last, sizeof w->last, "key %s '%c' mods %X", ev->pressed ? "down" : "up",
                     (char)ev->key.ch, ev->modifiers);
        else
            snprintf(w->last, sizeof w->last, "key %s hid 0x%02X mods %X",
                     ev->pressed ? "down" : "up", ev->key.hid, ev->modifiers);
        break;
    case FC_EV_MOUSE_BUTTON:
        snprintf(w->last, sizeof w->last, "button %u %s at %d,%d", ev->mouse_button.button,
                 ev->pressed ? "down" : "up", ev->mouse_button.x, ev->mouse_button.y);
        if (ev->pressed && ev->mouse_button.button == FC_BUTTON_RIGHT)
            open_menu(w, ev->mouse_button.x, ev->mouse_button.y);
        break;
    case FC_EV_MOUSE_MOTION:
        snprintf(w->last, sizeof w->last, "mouse %d,%d moved %d,%d buttons %u",
                 ev->mouse_motion.x, ev->mouse_motion.y, ev->mouse_motion.dx,
                 ev->mouse_motion.dy, ev->mouse_motion.buttons);
        break;
    default:
        return;
    }
    redraw(w);
}

int main(int argc, char **argv)
{
    bool slow = argc == 2 && strcmp(argv[1], "slow") == 0;
    if (wm_connect() < 0) {
        fprintf(stderr, "wmdemo: can't reach the window manager (start `wm &`): %s\n",
                strerror(errno));
        return 1;
    }
    for (int i = 9; i < (int)sizeof fvb; i++)   // a 16x16 checkerboard of colors
        fvb[i] = (uint8_t)((((i - 9) / 8 + (i - 9) % 8) % 2) ? 0x9C : 0xC9);
    upload_image();
    for (int i = 0; i < WINDOWS; i++) {
        char title[32];
        bool fixed = i == 2;
        snprintf(title, sizeof title, "wmdemo %d%s%s", i + 1, fixed ? " (fixed)" : "",
                 slow ? " (slow)" : "");
        wm_window_spec s = { .x = WM_PLACE_AUTO, .y = WM_PLACE_AUTO, .w = 280, .h = 120,
                             .background = 8, .motion = slow || i == 0, .fixed = fixed,
                             .title = title };
        wins[i].id = wm_window_create(&s);
        strcpy(wins[i].last, "-");
        if (wins[i].id < 0) {
            fprintf(stderr, "wmdemo: window: %s\n", strerror(errno));
            return 1;
        }
    }
    send_menus(wins[0].id);
    int open = WINDOWS;
    wm_event ev;
    while (open > 0 && wm_event_next(&ev, -1) == 1) {
        demo_win *w = find(ev.window);
        switch (ev.type) {
        case WM_EV_CARD:
            card(&ev.card);
            break;
        case WM_EV_GEOMETRY:
            if (w != NULL)
                w->r = ev.geometry;
            break;
        case WM_EV_FOCUS:
            if (w != NULL) {
                w->focused = ev.focus_in;
                redraw(w);
            }
            break;
        case WM_EV_CLOSE_REQUESTED:
            if (w != NULL) {
                wm_window_destroy(w->id);
                w->id = -1;
                open--;
            }
            break;
        case WM_EV_STATE: {
            static const char *const states[] = { "normal", "minimized", "maximized" };
            uint8_t st = ev.state.state;
            printf("wmdemo: window %u state %s\n", ev.state.window, st < 3 ? states[st] : "?");
            if (w != NULL) {
                w->state = st;
                if (w == &wins[0])
                    send_menus(w->id);   // Maximize's check mark
            }
            break;
        }
        case WM_EV_LOST:
            upload_image();   // the windows' Exposes redraw it
            break;
        case WM_EV_POPUP_OUTSIDE:
            close_menu();
            break;
        case WM_EV_THEME_CHANGED:
            break;   // its colors are its own
        case WM_EV_MENU_POPUP_DONE:
            break;   // it opens no popup menus (uidemo does)
        case WM_EV_FRAME:
            break;   // it asks for no frame events
        case WM_EV_SCREEN:
            break;   // it keeps its window as is
        case WM_EV_ERROR:
            fprintf(stderr, "wmdemo: %s refused: %s\n", wm_msg_name(ev.error.msg_type),
                    strerror(ev.error.err));
            break;
        case WM_EV_MENU: {
            uint16_t id = ev.menu.id;
            const char *name = id < sizeof names / sizeof names[0] && names[id] ? names[id] : "?";
            printf("wmdemo: menu: window %u item %u (%s)\n", ev.menu.window, id, name);
            if (w != NULL)
                snprintf(w->last, sizeof w->last, "menu: %s", name);
            if (id == ID_AUTO_SAVE) {
                auto_save = !auto_save;
                send_menus(ev.menu.window);
            }
            if (id == ID_MINIMIZE)
                wm_window_state(ev.menu.window, WM_STATE_MINIMIZED);
            if (id == ID_MAXIMIZE && w != NULL)
                wm_window_state(ev.menu.window, w->state == WM_STATE_MAXIMIZED ? WM_STATE_NORMAL
                                                                              : WM_STATE_MAXIMIZED);
            if (id == ID_QUIT)
                open = 0;
            else if (w != NULL)
                redraw(w);
            break;
        }
        }
        if (slow)
            sleep(5);
    }
    if (open > 0)
        fprintf(stderr, "wmdemo: %s\n", strerror(errno));
    wm_disconnect();
    return 0;
}
