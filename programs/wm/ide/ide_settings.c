// ide_settings.c -- Edit > Settings...: a modal dialog with the pages Editor, Colors,
// Layout, Run and Files on a tab strip (task 9.5e5). It edits a copy of app.conf; OK checks
// it, writes the changed keys (ide_conf_commit) and applies it (ide_conf_apply).
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "ide.h"
#include "ui_font.h"

enum { P_EDITOR, P_COLORS, P_LAYOUT, P_RUN, P_FILES, P_COUNT };

static const char *const page_name[P_COUNT] = { "Editor", "Colors", "Layout", "Run", "Files" };
static const char *const class_label[IDE_CONF_CLASSES] = {
    "Normal text", "Keywords", "Built-in names", "Strings", "Numbers", "Comments", "Operators",
    "Headings", "Emphasis", "Code spans", "Links", "Types",
};
static const char *const check_label[6] = {
    "Insert spaces for Tab", "Vi mode", "Auto-indent", "Line numbers", "Highlight matching brackets",
    "Code folding",
};

static struct {
    ui_window *dlg;
    ui_widget *tabs, *page[P_COUNT];
    ui_widget *font_name, *tab_width, *chk[6];
    ui_widget *color[IDE_CONF_CLASSES];
    ui_widget *tree[2], *toolbar, *statusbar, *out_height;
    ui_widget *save, *clear, *lua;
    ui_widget *md[3], *reopen;
    char font[IDE_PATH_MAX];   // the font name being edited
} d;

// The font label shows the font's short name.
static void show_font(void)
{
    char text[IDE_PATH_MAX + 16];
    ui_font_display_name(d.font, text, sizeof text);
    ui_widget_set_text(d.font_name, text);
}

static void select_page(int p)
{
    for (int i = 0; i < P_COUNT; i++)
        ui_widget_show(d.page[i], i == p);
}

// The widgets of page p show the settings in c.
static void load_page(int p, const ide_conf *c)
{
    char t[16];
    switch (p) {
    case P_EDITOR: {
        const bool on[6] = { c->tab_spaces, c->vi, c->auto_indent, c->line_numbers, c->brackets, c->folding };
        snprintf(d.font, sizeof d.font, "%s", c->font);
        show_font();
        snprintf(t, sizeof t, "%d", c->tab_width);
        ui_widget_set_text(d.tab_width, t);
        for (int i = 0; i < 6; i++)
            ui_check_set(d.chk[i], on[i]);
        break;
    }
    case P_COLORS:
        for (int i = 0; i < IDE_CONF_CLASSES; i++)
            ui_color_dropdown_select(d.color[i], c->color[i]);
        break;
    case P_LAYOUT:
        ui_radio_set(d.tree[c->tree_right ? 1 : 0]);
        ui_check_set(d.toolbar, c->toolbar);
        ui_check_set(d.statusbar, c->statusbar);
        snprintf(t, sizeof t, "%d", c->output_height);
        ui_widget_set_text(d.out_height, t);
        break;
    case P_RUN:
        ui_check_set(d.save, c->save_before_run);
        ui_check_set(d.clear, c->clear_output);
        ui_widget_set_text(d.lua, c->lua);
        break;
    case P_FILES:
        ui_radio_set(d.md[c->md_open]);
        ui_check_set(d.reopen, c->reopen);
        break;
    }
}

static void bad_value(const char *what)
{
    ui_message_box_run(d.dlg, "Settings", what, UI_MB_OK | UI_MB_ERROR);
}

// A whole number in a field, min..max; false (a box said why) otherwise.
static bool read_int(ui_widget *field, const char *name, int min, int max, int *out)
{
    const char *s = ui_widget_text(field);
    char *end, msg[80];
    long v = strtol(s, &end, 10);
    if (s[0] == '\0' || *end != '\0' || v < min || v > max) {
        snprintf(msg, sizeof msg, "%s must be a number from %d to %d.", name, min, max);
        bad_value(msg);
        return false;
    }
    *out = (int)v;
    return true;
}

// The settings of the widgets into c; false: a value is wrong (a box said so, the dialog stays).
static bool read_all(ide_conf *c)
{
    if (!read_int(d.tab_width, "Tab width", 1, 16, &c->tab_width)
        || !read_int(d.out_height, "Output height", 48, 1024, &c->output_height))
        return false;
    snprintf(c->font, sizeof c->font, "%s", d.font);
    bool *flag[6] = { &c->tab_spaces, &c->vi, &c->auto_indent, &c->line_numbers, &c->brackets, &c->folding };
    for (int i = 0; i < 6; i++)
        *flag[i] = ui_check_get(d.chk[i]);
    for (int i = 0; i < IDE_CONF_CLASSES; i++) {
        int col = ui_color_dropdown_color(d.color[i]);
        c->color[i] = col >= 0 ? col : -1;
    }
    c->tree_right = ui_radio_get(d.tree[1]);
    c->toolbar = ui_check_get(d.toolbar);
    c->statusbar = ui_check_get(d.statusbar);
    c->save_before_run = ui_check_get(d.save);
    c->clear_output = ui_check_get(d.clear);
    const char *lua = ui_widget_text(d.lua);
    struct stat st;
    if (stat(lua, &st) != 0 || !S_ISREG(st.st_mode)) {
        char msg[IDE_PATH_MAX + 48];
        snprintf(msg, sizeof msg, "The interpreter %s is not a file.", lua);
        bad_value(msg);
        return false;
    }
    snprintf(c->lua, sizeof c->lua, "%s", lua);
    c->md_open = ui_radio_get(d.md[1]) ? IDE_MD_EDITOR : ui_radio_get(d.md[2]) ? IDE_MD_VIEWER : IDE_MD_ASK;
    c->reopen = ui_check_get(d.reopen);
    return true;
}

static void on_ok(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    ide_conf next = app.conf;
    if (!read_all(&next))
        return;
    if (!ide_conf_commit(&next)) {
        char msg[96];
        snprintf(msg, sizeof msg, "Can't save the settings: %s", strerror(errno));
        bad_value(msg);
        return;
    }
    ui_dialog_end(d.dlg, UI_ID_OK);
}

static void on_cancel(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    ui_dialog_end(d.dlg, UI_ID_CANCEL);
}

static void on_defaults(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    ide_conf def;
    ide_conf_defaults(&def);
    int p = ui_tabs_selected(d.tabs);
    if (p >= 0)
        load_page(p, &def);
}

static void on_tab(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    select_page(ui_tabs_selected(d.tabs));
}

static void on_font(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    char f[IDE_PATH_MAX];
    snprintf(f, sizeof f, "%s", d.font);
    if (ui_font_dialog_run(d.dlg, "Editor Font", f, sizeof f) == UI_ID_OK) {
        snprintf(d.font, sizeof d.font, "%s", f);
        show_font();
    }
}

static bool build(void)
{
    d.tabs = ui_tabs_new(d.dlg, 8, 4, 404);
    for (int i = 0; i < P_COUNT; i++) {
        d.page[i] = ui_group_new(d.dlg, 8, 4 + ui_tabs_height(0), 404, 284, NULL);
        if (d.page[i] == NULL || d.tabs == NULL || ui_tabs_add(d.tabs, page_name[i], i) < 0)
            return false;
    }
    ui_widget *p = d.page[P_EDITOR];
    ui_label_new(p, 8, 14, 50, 16, "Font:");
    d.font_name = ui_label_new(p, 64, 14, 130, 16, "");
    ui_widget *change = ui_button_new(p, 200, 10, 96, 24, "Change...");
    ui_label_new(p, 8, 48, 70, 16, "Tab width:");
    d.tab_width = ui_field_new(p, 84, 44, 40, 0);
    for (int i = 0; i < 6; i++)
        d.chk[i] = ui_check_new(p, 8, 76 + 24 * i, 0, 20, check_label[i]);
    p = d.page[P_COLORS];
    for (int i = 0; i < IDE_CONF_CLASSES; i++) {
        ui_label_new(p, 8, 8 + 22 * i + 4, 100, 16, class_label[i]);
        d.color[i] = ui_color_dropdown_new(p, 112, 8 + 22 * i, 170, true);   // "none": the default
    }
    p = d.page[P_LAYOUT];
    ui_label_new(p, 8, 14, 90, 16, "Tree on the:");
    d.tree[0] = ui_radio_new(p, 100, 12, 0, 20, "Left");
    d.tree[1] = ui_radio_new(p, 170, 12, 0, 20, "Right");
    ui_label_new(p, 240, 14, 160, 16, "(from the next start)");
    d.toolbar = ui_check_new(p, 8, 44, 0, 20, "Toolbar");
    d.statusbar = ui_check_new(p, 8, 68, 0, 20, "Status bar");
    ui_label_new(p, 8, 102, 100, 16, "Output height:");
    d.out_height = ui_field_new(p, 112, 98, 56, 0);
    ui_label_new(p, 176, 102, 40, 16, "px");
    p = d.page[P_RUN];
    d.save = ui_check_new(p, 8, 12, 0, 20, "Save all files before Run");
    d.clear = ui_check_new(p, 8, 36, 0, 20, "Clear the output at each run");
    ui_label_new(p, 8, 74, 120, 16, "Lua interpreter:");
    d.lua = ui_field_new(p, 8, 94, 380, 0);
    p = d.page[P_FILES];
    ui_label_new(p, 8, 14, 200, 16, "Markdown files open in:");
    d.md[0] = ui_radio_new(p, 24, 36, 0, 20, "Ask each time");
    d.md[1] = ui_radio_new(p, 24, 60, 0, 20, "The editor");
    d.md[2] = ui_radio_new(p, 24, 84, 0, 20, "The viewer");
    d.reopen = ui_check_new(p, 8, 122, 0, 20, "Reopen the last project at start");
    int by = 4 + ui_tabs_height(0) + 284 + 8;
    ui_widget *defaults = ui_button_new(d.dlg, 8, by, 120, 26, "Restore Defaults");
    ui_widget *ok = ui_button_new(d.dlg, 242, by, 80, 26, "OK");
    ui_widget *cancel = ui_button_new(d.dlg, 332, by, 80, 26, "Cancel");
    if (change == NULL || d.tab_width == NULL || d.out_height == NULL || d.lua == NULL || d.reopen == NULL
        || defaults == NULL || ok == NULL || cancel == NULL)
        return false;
    for (int i = 0; i < 6; i++)
        if (d.chk[i] == NULL)
            return false;
    for (int i = 0; i < IDE_CONF_CLASSES; i++)
        if (d.color[i] == NULL)
            return false;
    if (d.tree[1] == NULL || d.toolbar == NULL || d.statusbar == NULL || d.save == NULL || d.clear == NULL
        || d.md[2] == NULL || d.font_name == NULL)
        return false;
    ui_field_set_max_length(d.tab_width, 2);
    ui_field_set_max_length(d.out_height, 4);
    ui_field_set_max_length(d.lua, IDE_PATH_MAX - 1);
    for (int i = 0; i < P_COUNT; i++)
        load_page(i, &app.conf);
    ui_tabs_select(d.tabs, P_EDITOR);
    select_page(P_EDITOR);
    ui_on(d.tabs, UI_CHANGED, on_tab, NULL);
    ui_on(change, UI_CLICKED, on_font, NULL);
    ui_on(defaults, UI_CLICKED, on_defaults, NULL);
    ui_on(ok, UI_CLICKED, on_ok, NULL);
    ui_on(cancel, UI_CLICKED, on_cancel, NULL);
    ui_window_set_default(d.dlg, ok);
    ui_window_set_cancel(d.dlg, cancel);
    return true;
}

void ide_settings_run(void)
{
    memset(&d, 0, sizeof d);
    d.dlg = ui_dialog_new(app.win, "IDE Settings", 420, 4 + ui_tabs_height(0) + 284 + 8 + 26 + 8, 0);
    if (d.dlg == NULL || !build()) {
        fprintf(stderr, "ide: settings dialog: can't make the widgets: %s\n", strerror(errno));
        if (d.dlg != NULL)
            ui_widget_destroy(d.dlg);
        ui_message_box_run(app.win, "IDE", "Can't open the settings", UI_MB_OK | UI_MB_ERROR);
        return;
    }
    if (ui_dialog_run(d.dlg) == UI_ID_OK)
        ide_conf_apply();
    ide_refresh();
}
