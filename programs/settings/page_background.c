// The Background page (task 9.4f-a): the desktop's color, pattern and
// pattern color ([wm] desktop, desktop_pattern, desktop_pattern_color), with
// a preview drawn as the WM draws the desktop.
#include <stdio.h>
#include <string.h>

#include "settings.h"
#include "settings_widgets.h"

enum { K_COLOR, K_PATTERN, K_PATTERN_COLOR, K_COUNT };
static sm_key keys[K_COUNT] = {
    { .section = "wm", .key = "desktop" },
    { .section = "wm", .key = "desktop_pattern" },
    { .section = "wm", .key = "desktop_pattern_color" },
};
static sm_model model = { .ops = &settings_config_ops, .keys = keys, .n = K_COUNT };

static const char *const patterns[] = { "none", "dots", "checker" };
static const char *const pattern_labels[] = { "None", "Dots", "Checker" };
#define NPATTERNS 3

static struct {
    ui_widget *color, *pattern_color, *swatch, *radios[NPATTERNS], *preview, *pattern_color_label;
} w;

static void refresh(void)
{
    const char *color = sm_get(&model, K_COLOR), *pattern = sm_get(&model, K_PATTERN);
    const char *pcolor = sm_get(&model, K_PATTERN_COLOR);
    ui_swatch_set(w.swatch, sw_color_of(color));
    sw_preview_set(w.preview, color, pattern, pcolor);
    bool none = pattern == NULL || strcmp(pattern, "none") == 0;
    ui_widget_enable(w.pattern_color, !none);
    ui_widget_enable(w.pattern_color_label, !none);
}

static void load(void)
{
    const char *c = sm_get(&model, K_COLOR), *p = sm_get(&model, K_PATTERN);
    const char *pc = sm_get(&model, K_PATTERN_COLOR);
    ui_color_dropdown_select(w.color, sw_color_of(c));
    ui_color_dropdown_select(w.pattern_color, sw_color_of(pc));
    for (int i = 0; i < NPATTERNS; i++)
        if (p != NULL && strcmp(p, patterns[i]) == 0)
            ui_radio_set(w.radios[i]);
    refresh();
}

static void on_dropdown(ui_widget *dd, int event, void *arg, void *user)
{
    (void)event; (void)arg;
    char v[8];
    sw_color_string(ui_color_dropdown_color(dd), v, sizeof v);
    sm_set(&model, (int)(intptr_t)user, v);
    refresh();
    settings_edited();
}

static void on_radio(ui_widget *r, int event, void *arg, void *user)
{
    (void)r; (void)event; (void)arg;
    sm_set(&model, K_PATTERN, patterns[(intptr_t)user]);
    refresh();
    settings_edited();
}

static bool build(ui_widget *box, int width, int height)
{
    (void)width; (void)height;
    w.color = ui_color_dropdown_new(box, 112, 0, 72, false);
    w.swatch = ui_swatch_new(box, 192, 0, 40, 22);
    ui_label_new(box, 0, 3, 108, 16, "Desktop color:");
    ui_widget *group = ui_group_new(box, 0, 36, 176, 84, "Pattern");
    for (int i = 0; group != NULL && i < NPATTERNS; i++)
        w.radios[i] = ui_radio_new(group, 8, 18 + i * 20, 150, 20, pattern_labels[i]);
    w.pattern_color_label = ui_label_new(box, 0, 133, 108, 16, "Pattern color:");
    w.pattern_color = ui_color_dropdown_new(box, 112, 130, 72, false);
    ui_widget *pgroup = ui_group_new(box, 0, 164, 176, 104, "Preview");
    w.preview = pgroup != NULL ? sw_preview_new(pgroup, 8, 18, 160, 78) : NULL;
    if (w.color == NULL || w.swatch == NULL || group == NULL || w.pattern_color == NULL
        || w.pattern_color_label == NULL || w.preview == NULL)
        return false;
    for (int i = 0; i < NPATTERNS; i++) {
        if (w.radios[i] == NULL)
            return false;
        ui_on(w.radios[i], UI_CHANGED, on_radio, (void *)(intptr_t)i);
    }
    ui_on(w.color, UI_CHANGED, on_dropdown, (void *)(intptr_t)K_COLOR);
    ui_on(w.pattern_color, UI_CHANGED, on_dropdown, (void *)(intptr_t)K_PATTERN_COLOR);
    return true;
}

static void applied(void)
{
    settings_theme_reload();
}

settings_page page_background = {
    .name = "Background", .model = &model, .build = build, .load = load, .applied = applied,
};
