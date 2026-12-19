// settings: the system's Settings app (task 9.4f). A fixed window with a list
// of pages on the left and the selected page on the right; Apply, Revert and
// Restore defaults under it. See settings.h for the page interface.
//
//   settings
#include <ace/config.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <wm_client.h>

#include "settings.h"

#define WIN_W 480
#define WIN_H 336
#define MARGIN 8
#define LIST_W 104
#define BUTTON_H 24
#define PAGE_X (MARGIN + LIST_W + 8)
#define PAGE_W (WIN_W - PAGE_X - MARGIN)
#define PAGE_H (WIN_H - 2 * MARGIN - BUTTON_H - 8)

static settings_page *const pages[] = { &page_background, &page_appearance, &page_screensaver,
                                        &page_datetime, &page_system, &page_ramdisk, &page_processes, &page_memory,
                                        &page_services };
#define NPAGES ((int)(sizeof pages / sizeof pages[0]))

static struct {
    ui_window *win;
    ui_widget *list, *apply, *revert, *restore;
    ui_widget *boxes[NPAGES];
    int cur;
} app;

// ---- The config -----------------------------------------------------------------------------

static int cfg_has(const char *s, const char *k) { return ace_config_has(s, k); }
static int cfg_get(const char *s, const char *k, char *b, size_t n) { return ace_config_get(s, k, "", b, n); }

const sm_ops settings_config_ops = { cfg_has, cfg_get, ace_config_set, ace_config_unset };

void settings_theme_reload(void)
{
    if (wm_theme_reload() < 0)
        fprintf(stderr, "settings: wm_theme_reload: %s\n", strerror(errno));
}

// ---- Messages and buttons --------------------------------------------------------------------

ui_window *settings_window(void) { return app.win; }

void settings_say(const char *text, unsigned icon)
{
    ui_message_box_run(app.win, "Settings", text, UI_MB_OK | icon);
}

static void update_buttons(void)
{
    const sm_model *m = pages[app.cur]->model;
    bool keys = m->n > 0;   // a page with no keys (Processes) has nothing to apply
    bool dirty = sm_dirty(m);
    ui_widget_enable(app.apply, keys && dirty);
    ui_widget_enable(app.revert, keys && dirty);
    ui_widget_enable(app.restore, keys);
}

void settings_edited(void)
{
    update_buttons();
}

static void say_key_failed(const sm_key *k, const char *verb)
{
    char text[160];
    snprintf(text, sizeof text, "Can't %s %s.%s: %s", verb, k->section, k->key,
             errno == ENODEV ? "no SD card" : strerror(errno));
    settings_say(text, UI_MB_ERROR);
}

// ---- Apply, Revert, Restore -------------------------------------------------------------------

static bool apply_page(void)
{
    settings_page *p = pages[app.cur];
    const char *why = p->check != NULL ? p->check() : NULL;
    if (why != NULL) {
        settings_say(why, UI_MB_WARNING);
        return false;
    }
    int failed = 0;
    if (sm_apply(p->model, &failed) < 0) {
        say_key_failed(&p->model->keys[failed], "save");
        update_buttons();
        return false;
    }
    if (p->applied != NULL)
        p->applied();
    update_buttons();
    return true;
}

static void revert_page(void)
{
    settings_page *p = pages[app.cur];
    sm_revert(p->model);
    p->load();
    update_buttons();
}

static void on_apply(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    apply_page();
}

static void on_revert(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    revert_page();
}

static void on_restore(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    settings_page *p = pages[app.cur];
    if (ui_message_box_run(app.win, "Settings",
                           "Restore the default values of this page?",
                           UI_MB_YES_NO | UI_MB_QUESTION | UI_MB_DEFAULT2) != UI_ID_YES)
        return;
    int failed = 0;
    if (sm_restore(p->model, &failed) < 0) {
        say_key_failed(&p->model->keys[failed], "restore");
        sm_load(p->model, NULL);
    }
    p->load();
    if (p->applied != NULL)
        p->applied();
    update_buttons();
}

// Leaving the page (another page, or closing): with edits, ask. false: stay.
static bool may_leave(void)
{
    settings_page *p = pages[app.cur];
    if (!sm_dirty(p->model))
        return true;
    char text[96];
    snprintf(text, sizeof text, "Apply your changes to %s? (No throws them away.)", p->name);
    switch (ui_message_box_run(app.win, "Settings", text, UI_MB_YES_NO_CANCEL | UI_MB_QUESTION)) {
    case UI_ID_YES:
        return apply_page();
    case UI_ID_NO:
        revert_page();
        return true;
    default:
        return false;
    }
}

// ---- Pages --------------------------------------------------------------------------------------

static void show_page(int i)
{
    if (pages[app.cur]->hidden != NULL)
        pages[app.cur]->hidden();
    ui_widget_show(app.boxes[app.cur], false);
    app.cur = i;
    ui_widget_show(app.boxes[i], true);
    if (pages[i]->shown != NULL)
        pages[i]->shown();
    update_buttons();
}

static void on_page_picked(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    int sel = ui_list_selected(app.list);
    if (sel < 0 || sel == app.cur)
        return;
    if (may_leave())
        show_page(sel);
    else
        ui_list_select(app.list, app.cur, true);   // silent: back on the current page
}

static void on_close(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    if (may_leave())
        ui_quit();
}

// ---- Main ---------------------------------------------------------------------------------------

static bool build(void)
{
    app.win = ui_window_new("Settings", WIN_W, WIN_H, 0);
    if (app.win == NULL)
        return false;
    int buttons_y = WIN_H - MARGIN - BUTTON_H;
    app.list = ui_list_new(app.win, MARGIN, MARGIN, LIST_W, WIN_H - 2 * MARGIN - BUTTON_H - 8, 0);
    app.restore = ui_button_new(app.win, PAGE_X, buttons_y, 120, BUTTON_H, "Restore defaults");
    app.revert = ui_button_new(app.win, WIN_W - MARGIN - 2 * 76 - 6, buttons_y, 76, BUTTON_H, "Revert");
    app.apply = ui_button_new(app.win, WIN_W - MARGIN - 76, buttons_y, 76, BUTTON_H, "Apply");
    if (app.list == NULL || app.restore == NULL || app.revert == NULL || app.apply == NULL)
        return false;
    for (int i = 0; i < NPAGES; i++) {
        settings_page *p = pages[i];
        app.boxes[i] = ui_widget_new(app.win, ui_default_proc, PAGE_X, MARGIN, PAGE_W, PAGE_H, 0);
        if (app.boxes[i] == NULL || !p->build(app.boxes[i], PAGE_W, PAGE_H))
            return false;
        int failed = 0;
        if (sm_load(p->model, &failed) < 0)   // after build: a page fills its keys there
            fprintf(stderr, "settings: can't read %s.%s: %s\n", p->model->keys[failed].section,
                    p->model->keys[failed].key, strerror(errno));
        p->load();
        ui_widget_show(app.boxes[i], i == 0);
        ui_list_add(app.list, p->name, i);
    }
    ui_list_select(app.list, 0, true);
    ui_on(app.list, UI_CHANGED, on_page_picked, NULL);
    ui_on(app.apply, UI_CLICKED, on_apply, NULL);
    ui_on(app.revert, UI_CLICKED, on_revert, NULL);
    ui_on(app.restore, UI_CLICKED, on_restore, NULL);
    ui_on(app.win, UI_CLOSE, on_close, NULL);
    return true;
}

int main(int argc, char **argv)
{
    (void)argv;
    if (argc > 1) {
        fprintf(stderr, "usage: settings\n");
        return 2;
    }
    if (ui_init() != 0) {
        fprintf(stderr, "settings: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    if (!build()) {
        fprintf(stderr, "settings: can't make the window: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    if (pages[0]->shown != NULL)
        pages[0]->shown();
    update_buttons();
    ui_widget_focus(app.list);
    ui_run();
    ui_exit();
    return 0;
}
