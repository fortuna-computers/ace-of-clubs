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

int uib_window_create(const char *title, int w, int h, uint8_t background, bool fixed,
                      int owner, bool modal)
{
    wm_window_spec spec = { .x = WM_PLACE_AUTO, .y = WM_PLACE_AUTO, .w = w, .h = h,
                            .background = background, .motion = true, .fixed = fixed,
                            .title = title, .modal = modal, .owner = owner };
    return wm_window_create(&spec);
}

int uib_popup_create(int x, int y, int w, int h, uint8_t background)
{
    wm_window_spec spec = { .x = x, .y = y, .w = w, .h = h, .background = background,
                            .motion = true, .popup = true };
    return wm_window_create(&spec);
}

int uib_screen(int *w, int *h)
{
    const wm_info *info = wm_screen();
    if (info == NULL)
        return -1;
    *w = info->width;
    *h = info->height;
    return 0;
}

int uib_window_destroy(int win)
{
    return wm_window_destroy(win);
}

int uib_window_title(int win, const char *title)
{
    return wm_window_title(win, title);
}

int uib_window_configure(int win, int x, int y, int w, int h)
{
    return wm_window_configure(win, x, y, w, h);
}

int uib_menu_set(int win, const wm_menu_item *items, size_t n)
{
    return wm_menu_set((uint16_t)win, items, n);
}

int uib_menu_popup(int win, int x, int y, const wm_menu_item *items, size_t n)
{
    return wm_menu_popup((uint16_t)win, x, y, items, n);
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

int uib_clip_set(uint8_t type, const void *data, size_t n)
{
    return wm_clip_set(type, data, n);
}

void *uib_clip_get(uint8_t *type, size_t *n)
{
    return wm_clip_get(type, n);
}

int uib_image_alloc(void)
{
    return wm_image_alloc();
}

int uib_image_free(int slot)
{
    return wm_image_free(slot);
}

int uib_font_alloc(void)
{
    return wm_font_alloc();
}

int uib_font_free(int slot)
{
    return wm_font_free(slot);
}

int uib_upload(int slot, const void *file, size_t n)
{
    return wm_upload(slot, file, n);
}

long uib_now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long)t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}
