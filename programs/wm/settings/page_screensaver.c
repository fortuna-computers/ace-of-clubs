// The Screen saver page (task 9.29c): which saver the WM runs (wm.screensaver),
// after how many idle minutes (wm.screensaver_minutes), and a Preview button.
// The WM rereads both keys in wm_theme_reload. See DECISIONS "Screen saver (9.29)".
#include <errno.h>
#include <spawn.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>

#include "settings.h"
#include "settings_text.h"

extern char **environ;

#define SYS_DIR "/sys/scrsavers"
#define SD_DIR "/sd/scrsavers"
#define DEFAULT_NAME "starfield"   // what an unset key means to the WM
#define DEFAULT_MINUTES 4          // index of 10 in stx_saver_minutes
#define REAP_MS 1000

enum { K_NAME, K_MINUTES, K_COUNT };
static sm_key keys[K_COUNT] = {
    { .section = "wm", .key = "screensaver" },
    { .section = "wm", .key = "screensaver_minutes" },
};
static sm_model model = { .ops = &settings_config_ops, .keys = keys, .n = K_COUNT };

static struct {
    ui_widget *saver, *minutes, *preview;
    char names[STX_SAVERS_MAX][STX_SAVER_NAME_MAX];
    int n;                         // how many names; item 0 is None, item n + 1 a missing one
    char missing[SM_VALUE_MAX];    // a file value in neither folder ("" when none)
    char custom[SM_VALUE_MAX];     // a minutes value the list lacks ("" when none)
    int reaper;                    // timer id while a preview may be running, 0: none
} w;

// ---- The widgets from the model ----------------------------------------------------------------

static bool saver_is_none(const char *v) { return v[0] == '\0' || strcmp(v, "none") == 0; }

// The name the drop-down shows now: "none", a listed name, or the missing one.
static const char *selected_name(void)
{
    int sel = ui_list_selected(w.saver);
    if (sel <= 0)
        return "none";
    return sel <= w.n ? w.names[sel - 1] : w.missing;
}

static const char *selected_minutes(void)
{
    static char text[16];
    int sel = ui_list_selected(w.minutes);
    if (sel < 0)
        sel = DEFAULT_MINUTES;
    if (sel >= STX_SAVER_MINUTES)
        return w.custom;
    snprintf(text, sizeof text, "%d", stx_saver_minutes[sel]);
    return text;
}

static void update_enable(void)
{
    bool on = !saver_is_none(selected_name());
    ui_widget_enable(w.minutes, on);
    ui_widget_enable(w.preview, on);
}

static void load_savers(void)
{
    ui_list_clear(w.saver);
    w.n = stx_saver_list(SD_DIR, SYS_DIR, w.names, STX_SAVERS_MAX);
    ui_list_add(w.saver, "None", 0);
    for (int i = 0; i < w.n; i++) {
        char label[STX_SAVER_NAME_MAX];
        stx_saver_label(w.names[i], label, sizeof label);
        ui_list_add(w.saver, label, i + 1);
    }
    w.missing[0] = '\0';
    const char *v = sm_get(&model, K_NAME);
    if (v == NULL)
        v = DEFAULT_NAME;
    int idx = 0;
    if (!saver_is_none(v)) {
        idx = -1;
        for (int i = 0; i < w.n; i++)
            if (strcmp(v, w.names[i]) == 0)
                idx = i + 1;
        if (idx < 0) {
            char t[SM_VALUE_MAX + 12];
            snprintf(w.missing, sizeof w.missing, "%s", v);
            snprintf(t, sizeof t, "Missing (%s)", v);
            ui_list_add(w.saver, t, w.n + 1);
            idx = w.n + 1;
        }
    }
    ui_list_select(w.saver, idx, true);
}

static void load_minutes(void)
{
    while (ui_list_count(w.minutes) > STX_SAVER_MINUTES)
        ui_list_remove(w.minutes, ui_list_count(w.minutes) - 1);
    w.custom[0] = '\0';
    const char *v = sm_get(&model, K_MINUTES);
    int idx = DEFAULT_MINUTES;
    if (v != NULL && v[0] != '\0') {
        idx = stx_saver_minutes_index(v);
        if (idx < 0) {
            char t[SM_VALUE_MAX + 24];
            snprintf(w.custom, sizeof w.custom, "%s", v);
            stx_saver_custom_text(v, t, sizeof t);
            ui_list_add(w.minutes, t, 0);
            idx = STX_SAVER_MINUTES;
        }
    }
    ui_list_select(w.minutes, idx, true);
}

static void load(void)
{
    load_savers();
    load_minutes();
    update_enable();
}

// ---- Edits ----------------------------------------------------------------------------------------

static void on_saver(ui_widget *d, int event, void *arg, void *user)
{
    (void)d; (void)event; (void)arg; (void)user;
    sm_set(&model, K_NAME, selected_name());
    update_enable();
    settings_edited();
}

static void on_minutes(ui_widget *d, int event, void *arg, void *user)
{
    (void)d; (void)event; (void)arg; (void)user;
    sm_set(&model, K_MINUTES, selected_minutes());
    settings_edited();
}

static void applied(void)
{
    settings_theme_reload();
}

// ---- Preview ----------------------------------------------------------------------------------------

static void on_reap(int id, void *user)
{
    (void)id; (void)user;
    while (waitpid(-1, NULL, WNOHANG) > 0)
        ;
}

static void on_preview(ui_widget *b, int event, void *arg, void *user)
{
    (void)b; (void)event; (void)arg; (void)user;
    const char *name = selected_name();
    if (saver_is_none(name))
        return;
    // The WM's lookup: the SD card's copy wins.
    char path[64];
    struct stat st;
    snprintf(path, sizeof path, "%s/%s", SD_DIR, name);
    if (stat(path, &st) != 0)
        snprintf(path, sizeof path, "%s/%s", SYS_DIR, name);
    char *argv[] = { path, NULL };
    pid_t pid;
    int err = posix_spawn(&pid, path, NULL, NULL, argv, environ);
    if (err != 0) {
        char text[128];
        snprintf(text, sizeof text, "Can't start %s: %s.", path, strerror(err));
        settings_say(text, UI_MB_ERROR);
        return;
    }
    if (w.reaper == 0)   // the saver ends on its own at the first input: collect it
        w.reaper = ui_timer(REAP_MS, true, on_reap, NULL);
}

// ---- Build --------------------------------------------------------------------------------------------

static bool build(ui_widget *box, int width, int height)
{
    (void)height;
    ui_label_new(box, 0, 3, 80, 16, "Screen saver:");
    w.saver = ui_dropdown_new(box, 90, 0, 150, 0);
    ui_label_new(box, 0, 35, 80, 16, "Start after:");
    w.minutes = ui_dropdown_new(box, 90, 32, 150, 0);
    w.preview = ui_button_new(box, 90, 68, 100, 24, "Preview");
    ui_label_new(box, 0, 104, width, 16, "Any key or mouse action ends the saver.");
    if (w.saver == NULL || w.minutes == NULL || w.preview == NULL)
        return false;
    ui_dropdown_set_rows(w.saver, 8);
    ui_dropdown_set_rows(w.minutes, 9);
    for (int i = 0; i < STX_SAVER_MINUTES; i++) {
        char t[16];
        snprintf(t, sizeof t, "%d minute%s", stx_saver_minutes[i], stx_saver_minutes[i] == 1 ? "" : "s");
        ui_list_add(w.minutes, t, i);
    }
    ui_on(w.saver, UI_CHANGED, on_saver, NULL);
    ui_on(w.minutes, UI_CHANGED, on_minutes, NULL);
    ui_on(w.preview, UI_CLICKED, on_preview, NULL);
    return true;
}

settings_page page_screensaver = {
    .name = "Screen saver", .model = &model, .build = build, .load = load, .applied = applied,
};
