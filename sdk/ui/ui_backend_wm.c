// The widget library's backend over the window manager's client library
// (ui_backend.h). Board only: the host tests use test/fake_backend.c.
#include "ui_backend.h"

#include <time.h>

int uib_connect(void)
{
    return wm_connect();
}

void uib_disconnect(void)
{
    wm_disconnect();
}

int uib_fd(void)
{
    return wm_fd();
}

int uib_window_create(const char *title, int w, int h, uint8_t background, bool fixed)
{
    wm_window_spec spec = { .x = WM_PLACE_AUTO, .y = WM_PLACE_AUTO, .w = w, .h = h,
                            .background = background, .motion = true, .fixed = fixed,
                            .title = title };
    return wm_window_create(&spec);
}

int uib_window_destroy(int win)
{
    return wm_window_destroy(win);
}

int uib_window_title(int win, const char *title)
{
    return wm_window_title(win, title);
}

int uib_menu_set(int win, const wm_menu_item *items, size_t n)
{
    return wm_menu_set((uint16_t)win, items, n);
}

int uib_draw(int win, const uint8_t *bytes, size_t n)
{
    return wm_draw(win, bytes, n);
}

int uib_theme_get(uint8_t *colors, int max)
{
    return wm_theme_get(colors, max);
}

int uib_event_next(wm_event *ev)
{
    return wm_event_next(ev, 0);
}

long uib_now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long)t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}
