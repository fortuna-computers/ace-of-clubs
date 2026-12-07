// wmdemo: a by-eye check of the window manager (task 9.0.3). Start `wm &`
// first. Two windows show the last key or mouse event they got and an
// uploaded image; a right click opens a small menu (a popup) that a click
// outside closes; the close box closes a window, and the program ends with
// the last one. After kshell the image is uploaded again (LOST).
// wmdemo slow: mouse motion on, and 5 s of sleep after each event, to see
// the WM merge motion instead of dropping a busy client.
#include <errno.h>
#include <fortuna_client.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <wm_client.h>

#define WINDOWS 2
#define MENU_ITEMS 3
#define MENU_W 90
#define LINE_H 16

typedef struct {
    int id;
    wm_rect r;              // client part on screen
    bool focused;
    char last[64];
} demo_win;

static demo_win wins[WINDOWS];
static int menu = -1;          // the popup, while open
static int menu_owner;         // the window it was opened from
static int image = -1;
static uint8_t fvb[9 + 8 * 16] = { 'F', 'B', 1, 16, 0, 16, 0, 255, 0 };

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
        snprintf(title, sizeof title, "wmdemo %d%s", i + 1, slow ? " (slow)" : "");
        wm_window_spec s = { .x = WM_PLACE_AUTO, .y = WM_PLACE_AUTO, .w = 280, .h = 120,
                             .background = 8, .motion = slow || i == 0, .title = title };
        wins[i].id = wm_window_create(&s);
        strcpy(wins[i].last, "-");
        if (wins[i].id < 0) {
            fprintf(stderr, "wmdemo: window: %s\n", strerror(errno));
            return 1;
        }
    }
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
        case WM_EV_LOST:
            upload_image();   // the windows' Exposes redraw it
            break;
        case WM_EV_POPUP_OUTSIDE:
            close_menu();
            break;
        case WM_EV_ERROR:
            fprintf(stderr, "wmdemo: %s refused: %s\n", wm_msg_name(ev.error.msg_type),
                    strerror(ev.error.err));
            break;
        }
        if (slow)
            sleep(5);
    }
    if (open > 0)
        fprintf(stderr, "wmdemo: %s\n", strerror(errno));
    wm_disconnect();
    return 0;
}
