// The fake window manager of the widget library's host tests (fake_backend.h).
#include "fake_backend.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <poll.h>
#include <string.h>

static char log_buf[1 << 16];
static size_t log_len;
static wm_event queue[256];
static int q_head, q_count;
static uint8_t theme[WM_THEME_COLORS_MAX];
static int theme_n;
static long clock_offset;   // the fake clock, in ms
static int next_window;
static int fail_event;
static int screen_w = 640, screen_h = 480;
static char *clip_text;
static size_t clip_len;
static uint8_t clip_type;
static int clip_err;
static int next_slot;
static int next_font = 8, font_err;   // card font slots 8-15
static int image_err, upload_err;   // the next uib_image_alloc / uib_upload fails with it

static void logf_(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void logf_(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(log_buf + log_len, sizeof log_buf - log_len, fmt, ap);
    va_end(ap);
    if (n > 0 && log_len + (size_t)n + 1 < sizeof log_buf) {
        log_len += (size_t)n;
        log_buf[log_len++] = '\n';
        log_buf[log_len] = '\0';
    }
}

void fake_reset(void)
{
    fake_clear();
    q_head = q_count = 0;
    clock_offset = 0;
    next_window = 0;
    fail_event = 0;
    screen_w = 640;
    screen_h = 480;
    fake_clip_put(0, "");
    clip_err = 0;
    next_slot = 0;
    next_font = 8;
    font_err = 0;
    image_err = upload_err = 0;
    const uint8_t dflt[WM_COLOR_COUNT] = { 15, 0, 5, 0, 5, 0, 15, 0, 3, 15, 0 };
    fake_set_theme(dflt, WM_COLOR_COUNT);
}

const char *fake_log(void)
{
    return log_buf;
}

void fake_clear(void)
{
    log_len = 0;
    log_buf[0] = '\0';
}

int fake_count(const char *text)
{
    int n = 0;
    const char *line = log_buf;
    while (*line != '\0') {
        const char *end = strchr(line, '\n');
        size_t len = end ? (size_t)(end - line) : strlen(line);
        char tmp[512];
        size_t k = len < sizeof tmp - 1 ? len : sizeof tmp - 1;
        memcpy(tmp, line, k);
        tmp[k] = '\0';
        n += strstr(tmp, text) != NULL;
        line += len + (end ? 1 : 0);
    }
    return n;
}

int fake_batches(void)
{
    return fake_count("batch ");
}

void fake_push(const wm_event *ev)
{
    queue[(q_head + q_count) % 256] = *ev;
    q_count++;
}

void fake_set_theme(const uint8_t *colors, int n)
{
    memcpy(theme, colors, (size_t)n);
    theme_n = n;
}

void fake_advance(long ms)
{
    clock_offset += ms;
}

void fake_fail_next_event(int err)
{
    fail_event = err;
}

void fake_clip_put(uint8_t type, const char *text)
{
    free(clip_text);
    clip_len = strlen(text);
    clip_text = strdup(text);
    clip_type = type;
}

const char *fake_clip(void)
{
    return clip_text != NULL ? clip_text : "";
}

void fake_clip_fail(int err)
{
    clip_err = err;
}

static void card(int win, FcEvent ev)
{
    ev.window = (uint16_t)win;
    fake_push(&(wm_event){ .type = WM_EV_CARD, .window = (uint16_t)win, .card = ev });
}

void fake_press(int win, int button, int x, int y, bool pressed)
{
    fake_press_mods(win, button, x, y, pressed, 0);
}

void fake_press_mods(int win, int button, int x, int y, bool pressed, unsigned mods)
{
    card(win, (FcEvent){ .type = FC_EV_MOUSE_BUTTON, .pressed = pressed, .modifiers = (uint8_t)mods,
                         .mouse_button = { .button = (uint8_t)button, .x = (int16_t)x,
                                           .y = (int16_t)y } });
}

void fake_press_double(int win, int button, int x, int y)
{
    fake_press_double_mods(win, button, x, y, 0);
}

void fake_press_double_mods(int win, int button, int x, int y, unsigned mods)
{
    card(win, (FcEvent){ .type = FC_EV_MOUSE_BUTTON, .pressed = true, .modifiers = (uint8_t)mods,
                         .mouse_button = { .button = (uint8_t)button, .x = (int16_t)x,
                                           .y = (int16_t)y, .double_click = true } });
}

void fake_move(int win, int x, int y, unsigned buttons)
{
    card(win, (FcEvent){ .type = FC_EV_MOUSE_MOTION,
                         .mouse_motion = { .x = (int16_t)x, .y = (int16_t)y,
                                           .buttons = (uint8_t)buttons } });
}

void fake_move_mods(int win, int x, int y, unsigned buttons, unsigned mods)
{
    card(win, (FcEvent){ .type = FC_EV_MOUSE_MOTION, .modifiers = (uint8_t)mods,
                         .mouse_motion = { .x = (int16_t)x, .y = (int16_t)y,
                                           .buttons = (uint8_t)buttons } });
}

void fake_key(int win, int hid, uint32_t ch, unsigned mods, bool pressed)
{
    card(win, (FcEvent){ .type = FC_EV_KEYBOARD, .pressed = pressed, .modifiers = (uint8_t)mods,
                         .key = { .hid = (uint8_t)hid, .ch = ch } });
}

void fake_expose(int win, int x, int y, int w, int h)
{
    card(win, (FcEvent){ .type = FC_EV_EXPOSE,
                         .expose = { (int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)h, 0 } });
}

void fake_wm(int type, int win)
{
    fake_push(&(wm_event){ .type = (wm_event_type)type, .window = (uint16_t)win });
}

void fake_geometry(int win, int x, int y, int w, int h)
{
    fake_push(&(wm_event){ .type = WM_EV_GEOMETRY, .window = (uint16_t)win,
                           .geometry = { (int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)h } });
}

void fake_set_screen(int w, int h)
{
    screen_w = w;
    screen_h = h;
}

// ---- The backend ------------------------------------------------------------------

int uib_connect(void)
{
    return 0;
}

void uib_disconnect(void)
{
    logf_("disconnect");
}

int uib_fd(void)
{
    return -1;
}

int uib_window_create(const char *title, int w, int h, uint8_t background, bool fixed,
                      int owner, bool modal)
{
    int id = ++next_window;
    char extra[32] = "";
    if (owner != 0 || modal)
        snprintf(extra, sizeof extra, " owner %d%s", owner, modal ? " modal" : "");
    logf_("create %d %dx%d bg%u%s%s \"%s\"", id, w, h, background, fixed ? " fixed" : "", extra,
          title);
    return id;
}

int uib_popup_create(int x, int y, int w, int h, uint8_t background)
{
    int id = ++next_window;
    logf_("popup %d %d,%d %dx%d bg%u", id, x, y, w, h, background);
    return id;
}

int uib_screen(int *w, int *h)
{
    *w = screen_w;
    *h = screen_h;
    return 0;
}

int uib_window_destroy(int win)
{
    logf_("destroy %d", win);
    return 0;
}

int uib_window_title(int win, const char *title)
{
    logf_("title %d \"%s\"", win, title);
    return 0;
}

int uib_window_configure(int win, int x, int y, int w, int h)
{
    logf_("configure %d %d,%d %dx%d", win, x, y, w, h);
    return 0;
}

int uib_menu_set(int win, const wm_menu_item *items, size_t n)
{
    (void)items;
    logf_("menu %d %zu", win, n);
    return 0;
}

int uib_menu_popup(int win, int x, int y, const wm_menu_item *items, size_t n)
{
    logf_("menu popup %d %d,%d %zu", win, x, y, n);
    for (size_t i = 0; i < n; i++)
        logf_("menu item %u f0x%x \"%s\"", items[i].id, items[i].flags,
              items[i].label != NULL ? items[i].label : "");
    return 0;
}

static int i16(const uint8_t *p)
{
    return (int16_t)(p[0] | p[1] << 8);
}

static int u16(const uint8_t *p)
{
    return p[0] | p[1] << 8;
}

int uib_draw(int win, const uint8_t *b, size_t n)
{
    logf_("batch %d", win);
    size_t at = 0;
    while (at < n) {
        const uint8_t *c = b + at;
        switch (c[0]) {
        case 0x9A:
            logf_("clip %d,%d %dx%d", i16(c + 1), i16(c + 3), u16(c + 5), u16(c + 7));
            at += 9;
            break;
        case 0x27:
            logf_("rect %d,%d %dx%d c%u%s", i16(c + 1), i16(c + 3), u16(c + 5), u16(c + 7), c[9],
                  c[10] ? " fill" : "");
            at += 11;
            break;
        case 0x24:
            logf_("line %d,%d %d,%d c%u", i16(c + 1), i16(c + 3), i16(c + 5), i16(c + 7), c[9]);
            at += 10;
            break;
        case 0x26:
            logf_("circle %d,%d r%d c%u%s", i16(c + 1), i16(c + 3), u16(c + 5), c[7],
                  c[8] ? " fill" : "");
            at += 9;
            break;
        case 0x28: {
            int len = u16(c + 9);
            char bg[8];
            if (c[8] == FC_TRANSPARENT)
                snprintf(bg, sizeof bg, "-");
            else
                snprintf(bg, sizeof bg, "%u", c[8]);
            logf_("text %d,%d f%d c%u bg%s \"%.*s\"", i16(c + 1), i16(c + 3), u16(c + 5), c[7], bg,
                  len, (const char *)c + 11);
            at += 11 + (size_t)len;
            break;
        }
        case 0x2E:
            logf_("scroll %d,%d c%u", i16(c + 1), i16(c + 3), c[5]);
            at += 6;
            break;
        case 0x29:
            logf_("image %d,%d s%d", i16(c + 1), i16(c + 3), u16(c + 5));
            at += 7;
            break;
        case 0x22:
            logf_("pixels %d c%u", u16(c + 1), c[3]);
            at += 4 + 4 * (size_t)u16(c + 1);
            break;
        case 0x2F:
            logf_("dotline %d,%d %d,%d c%u", i16(c + 1), i16(c + 3), i16(c + 5), i16(c + 7), c[9]);
            at += 10;
            break;
        case 0x30:
            logf_("dotbox %d,%d %dx%d c%u", i16(c + 1), i16(c + 3), u16(c + 5), u16(c + 7), c[9]);
            at += 10;
            break;
        case 0x31:
            logf_("bevel %d,%d %dx%d c%u c%u", i16(c + 1), i16(c + 3), u16(c + 5), u16(c + 7),
                  c[9], c[10]);
            at += 11;
            break;
        default:
            logf_("op 0x%02X", c[0]);
            return 0;
        }
    }
    return 0;
}

int uib_theme_get(uint8_t *colors, int max)
{
    int n = theme_n < max ? theme_n : max;
    memcpy(colors, theme, (size_t)n);
    return theme_n;
}

int uib_event_next(wm_event *ev)
{
    if (fail_event != 0) {
        errno = fail_event;
        fail_event = 0;
        return -1;
    }
    if (q_count == 0)
        return 0;
    *ev = queue[q_head];
    q_head = (q_head + 1) % 256;
    q_count--;
    return 1;
}

int uib_clip_set(uint8_t type, const void *data, size_t n)
{
    if (clip_err != 0) {
        errno = clip_err;
        clip_err = 0;
        return -1;
    }
    char *copy = malloc(n + 1);
    if (copy == NULL)
        return -1;
    memcpy(copy, data, n);
    copy[n] = '\0';
    free(clip_text);
    clip_text = copy;
    clip_len = n;
    clip_type = type;
    return 0;
}

void *uib_clip_get(uint8_t *type, size_t *n)
{
    if (clip_err != 0) {
        errno = clip_err;
        clip_err = 0;
        return NULL;
    }
    char *copy = malloc(clip_len + 1);
    if (copy == NULL)
        return NULL;
    memcpy(copy, fake_clip(), clip_len + 1);
    *type = clip_type;
    *n = clip_len;
    return copy;
}

// The tests link with -Wl,--wrap=poll. A wait in the event loop (ui_run, ui_dialog_run)
// would otherwise block for real on a timeout counted in fake time; here it ends at once,
// as if the time had passed, and the fake clock jumps by the wait.
int __real_poll(struct pollfd *fds, nfds_t n, int timeout);
int __wrap_poll(struct pollfd *fds, nfds_t n, int timeout)
{
    if (timeout <= 0)
        return __real_poll(fds, n, timeout);
    int r = __real_poll(fds, n, 0);
    if (r == 0)
        clock_offset += timeout;
    return r;
}

void fake_image_fail(int err)
{
    image_err = err;
}

void fake_upload_fail(int err)
{
    upload_err = err;
}

int uib_image_alloc(void)
{
    if (image_err != 0) {
        errno = image_err;
        image_err = 0;
        return -1;
    }
    logf_("image alloc %d", next_slot);
    return next_slot++;
}

int uib_image_free(int slot)
{
    logf_("image free %d", slot);
    return 0;
}

void fake_font_fail(int err)
{
    font_err = err;
}

int uib_font_alloc(void)
{
    if (font_err != 0) {
        errno = font_err;
        font_err = 0;
        return -1;
    }
    if (next_font > 15) {
        errno = ENOSPC;
        return -1;
    }
    logf_("font alloc %d", next_font);
    return next_font++;
}

int uib_font_free(int slot)
{
    logf_("font free %d", slot);
    return 0;
}

int uib_upload(int slot, const void *file, size_t n)
{
    if (upload_err != 0) {
        errno = upload_err;
        upload_err = 0;
        return -1;
    }
    const uint8_t *b = file;
    if (n >= 7)
        logf_("upload %d %dx%d %zu", slot, u16(b + 3), u16(b + 5), n);
    else
        logf_("upload %d %zu", slot, n);
    return 0;
}

long uib_now_ms(void)
{
    // Fully fake: only fake_advance() moves it, so timing tests are deterministic.
    return clock_offset;
}
