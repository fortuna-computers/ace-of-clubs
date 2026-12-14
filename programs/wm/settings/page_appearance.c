// The Appearance page (task 9.4f-a): a theme preset and every color key of the
// WM and the widgets (and the WM's font). The roles are a list; the selected
// one is edited with a drop-down and a swatch.
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "settings.h"
#include "settings_theme.h"
#include "settings_widgets.h"

#define BUILTIN_DIR "/sys/etc/themes"
#define USER_DIR "/sd/etc/themes"
#define THEME_FILE_MAX 4096

static sm_key keys[ST_NKEYS];
static sm_model model = { .ops = &settings_config_ops, .keys = keys, .n = ST_NKEYS };

static struct {
    ui_widget *theme, *roles, *value, *color, *color_none, *swatch, *value_label, *key_label;
    st_list themes;
    st_theme parsed[ST_THEMES_MAX];
    int role;
} w;

// ---- The theme files ---------------------------------------------------------------------------

static void scan_dir(const char *dir)
{
    DIR *d = opendir(dir);
    if (d == NULL)
        return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL)
        st_list_add(&w.themes, dir, e->d_name);
    closedir(d);
}

static void load_themes(void)
{
    scan_dir(BUILTIN_DIR);
    scan_dir(USER_DIR);
    st_list_sort(&w.themes);
    static char text[THEME_FILE_MAX];
    for (int i = 0; i < w.themes.n; i++) {
        FILE *f = fopen(w.themes.e[i].path, "r");
        size_t n = f != NULL ? fread(text, 1, sizeof text - 1, f) : 0;
        if (f != NULL)
            fclose(f);
        else
            fprintf(stderr, "settings: %s: can't read\n", w.themes.e[i].path);
        text[n] = '\0';
        st_parse(text, &w.parsed[i]);
    }
}

// ---- The widgets from the model ----------------------------------------------------------------

static void row_text(int i, char *out, size_t size)
{
    const char *v = sm_get(&model, i);
    snprintf(out, size, "%-19s%s", st_keys[i].label, v != NULL ? v : "-");
}

static void refresh_row(int i)
{
    char t[40];
    row_text(i, t, sizeof t);
    ui_list_set_text(w.roles, i, t);
}

static void sync_theme(void)
{
    const char *vals[ST_NKEYS];
    for (int i = 0; i < ST_NKEYS; i++)
        vals[i] = sm_get(&model, i);
    for (int t = 0; t < w.themes.n; t++) {
        if (st_matches(&w.parsed[t], vals)) {
            ui_list_select(w.theme, t, true);
            return;
        }
    }
    ui_list_select(w.theme, w.themes.n, true);   // Custom
}

static void show_role(void)
{
    const st_key *k = &st_keys[w.role];
    const char *v = sm_get(&model, w.role);
    ui_widget *shown = k->kind == ST_FONT ? w.value
                       : k->kind == ST_COLOR_NONE ? w.color_none : w.color;
    ui_widget *all[] = { w.value, w.color, w.color_none };
    for (int i = 0; i < 3; i++)
        ui_widget_show(all[i], all[i] == shown);
    if (k->kind == ST_FONT)
        sw_dropdown_select(w.value, v != NULL ? v : "");
    else
        ui_color_dropdown_select(shown, sw_color_of(v));
    ui_swatch_set(w.swatch, k->kind == ST_FONT ? -2 : sw_color_of(v));
    char hint[48];
    snprintf(hint, sizeof hint, "[%s] %s", k->section, k->key);
    ui_widget_set_text(w.key_label, hint);
    ui_widget_set_text(w.value_label, k->kind == ST_FONT ? "Font:" : "Color:");
}

static void load(void)
{
    for (int i = 0; i < ST_NKEYS; i++)
        refresh_row(i);
    sync_theme();
    show_role();
}

// ---- Callbacks ---------------------------------------------------------------------------------

static void on_role(ui_widget *l, int event, void *arg, void *user)
{
    (void)l; (void)event; (void)arg; (void)user;
    int sel = ui_list_selected(w.roles);
    if (sel < 0 || sel == w.role)
        return;
    w.role = sel;
    show_role();
}

static void on_value(ui_widget *dd, int event, void *arg, void *user)
{
    (void)event; (void)arg; (void)user;
    char v[8];
    if (st_keys[w.role].kind == ST_FONT) {
        sw_dropdown_value(dd, v, sizeof v);
    } else {
        int c = ui_color_dropdown_color(dd);
        sw_color_string(c, v, sizeof v);
        ui_swatch_set(w.swatch, c);
    }
    sm_set(&model, w.role, v);
    refresh_row(w.role);
    sync_theme();
    settings_edited();
}

static void on_theme(ui_widget *dd, int event, void *arg, void *user)
{
    (void)event; (void)arg; (void)user;
    int t = ui_list_selected(dd);
    if (t >= 0 && t < w.themes.n) {
        for (int i = 0; i < ST_NKEYS; i++)
            if (w.parsed[t].has[i])
                sm_set(&model, i, w.parsed[t].val[i]);
        load();
        settings_edited();
    } else {
        sync_theme();   // "Custom" is not a choice: back to what the fields say
    }
}

// ---- Build -------------------------------------------------------------------------------------

static bool build(ui_widget *box, int width, int height)
{
    (void)width;
    for (int i = 0; i < ST_NKEYS; i++) {
        keys[i].section = st_keys[i].section;
        keys[i].key = st_keys[i].key;
    }
    load_themes();
    ui_label_new(box, 0, 3, 56, 16, "Theme:");
    w.theme = ui_dropdown_new(box, 60, 0, 160, 0);
    w.roles = ui_list_new(box, 0, 32, 196, height - 32, 0);
    w.value_label = ui_label_new(box, 208, 36, 130, 16, "Color:");
    w.value = sw_number_dropdown(box, 208, 54, 72, 4);   // fonts
    w.color = ui_color_dropdown_new(box, 208, 54, 72, false);
    w.color_none = ui_color_dropdown_new(box, 208, 54, 72, true);
    w.swatch = ui_swatch_new(box, 288, 54, 40, 22);
    w.key_label = ui_label_new(box, 208, 86, 140, 16, "");
    if (w.theme == NULL || w.roles == NULL || w.value_label == NULL || w.value == NULL
        || w.color == NULL || w.color_none == NULL || w.swatch == NULL || w.key_label == NULL)
        return false;
    for (int t = 0; t < w.themes.n; t++)
        ui_list_add(w.theme, w.themes.e[t].name, t);
    ui_list_add(w.theme, "Custom", -1);
    ui_dropdown_set_rows(w.theme, 8);
    for (int i = 0; i < ST_NKEYS; i++)
        ui_list_add(w.roles, "", i);
    ui_list_select(w.roles, 0, true);
    ui_on(w.roles, UI_CHANGED, on_role, NULL);
    ui_on(w.value, UI_CHANGED, on_value, NULL);
    ui_on(w.color, UI_CHANGED, on_value, NULL);
    ui_on(w.color_none, UI_CHANGED, on_value, NULL);
    ui_on(w.theme, UI_CHANGED, on_theme, NULL);
    return true;
}

static void applied(void)
{
    settings_theme_reload();
}

settings_page page_appearance = {
    .name = "Appearance", .model = &model, .build = build, .load = load, .applied = applied,
};
