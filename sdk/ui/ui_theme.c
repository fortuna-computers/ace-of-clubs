// The theme's colors (ui_internal.h): the WM's table by role (THEME_GET),
// built-in defaults for the roles it doesn't send.
#include "ui_internal.h"

#include <errno.h>
#include <string.h>

// The [ui]/[wm] defaults (programs/etc/system.conf), by role.
static const uint8_t defaults[UI_COLOR_COUNT] = {
    [UI_COLOR_FACE] = 15,
    [UI_COLOR_TEXT] = 0,
    [UI_COLOR_TEXT_DISABLED] = 5,
    [UI_COLOR_EDGE] = 0,
    [UI_COLOR_BEVEL_LIGHT] = 5,
    [UI_COLOR_BEVEL_DARK] = 0,
    [UI_COLOR_FIELD] = 15,
    [UI_COLOR_FIELD_TEXT] = 0,
    [UI_COLOR_HIGHLIGHT] = 3,
    [UI_COLOR_HIGHLIGHT_TEXT] = 15,
    [UI_COLOR_FOCUS] = 0,
};

static uint8_t colors[UI_COLOR_COUNT];

void ui__theme_defaults(void)
{
    memcpy(colors, defaults, sizeof colors);
}

int ui__theme_fetch(void)
{
    uint8_t got[WM_THEME_COLORS_MAX];
    int n = uib_theme_get(got, WM_THEME_COLORS_MAX);
    if (n < 0)
        return ui__fail("ui_init", errno, "THEME_GET failed: %s", strerror(errno));
    ui__theme_defaults();
    for (int i = 0; i < n && i < UI_COLOR_COUNT; i++)
        colors[i] = got[i] <= 15 ? got[i] : defaults[i];
    return 0;
}

static void send_theme(ui_widget *w, void *ctx)
{
    (void)ctx;
    if (!w->dying)
        ui__send(w, UI_MSG_THEME, NULL);
}

void ui__theme_changed(void)
{
    ui__theme_fetch();
    for (ui_widget *r = ui_g.windows; r != NULL; r = r->win->next) {
        if (r->dying)
            continue;
        ui__visit(r, send_theme, NULL);
        ui__invalidate_all(r);
    }
}

int ui_color(int role)
{
    if (role < 0 || role >= UI_COLOR_COUNT)
        return ui__fail("ui_color", EINVAL, "unknown color role %d", role);
    return colors[role];
}
