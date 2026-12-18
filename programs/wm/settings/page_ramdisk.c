// The RAM drive page (task 9.4h): the startup setting fs.tmp_size (saved with
// Apply, applies at the next boot) and buttons that create or delete /tmp at
// once, which are not part of Apply.
#include <ace/fs.h>
#include <errno.h>
#include <size_util.h>
#include <stdio.h>
#include <string.h>

#include "settings.h"
#include "settings_text.h"

#define MOUNTS_MAX 8
#define REFRESH_MS 2000
#define DEFAULT_SIZE 4   // "1M", the index in stx_tmp_sizes

enum { K_SIZE, K_COUNT };
static sm_key keys[K_COUNT] = { { .section = "fs", .key = "tmp_size" } };
static sm_model model = { .ops = &settings_config_ops, .keys = keys, .n = K_COUNT };

static struct {
    ui_widget *startup, *size, *status, *create, *del;
    char custom[SM_VALUE_MAX];   // a file value the list lacks ("" when none): the extra last item
    int timer;                   // 0: none
} w;

// ---- The widgets from the model ----------------------------------------------------------------

// The value the drop-down shows now.
static const char *selected_value(void)
{
    int sel = ui_list_selected(w.size);
    if (sel < 0)
        return stx_tmp_sizes[DEFAULT_SIZE];
    return sel < STX_TMP_SIZES ? stx_tmp_sizes[sel] : w.custom;
}

static void update_size_enable(void)
{
    ui_widget_enable(w.size, ui_check_get(w.startup));
}

static void load(void)
{
    while (ui_list_count(w.size) > STX_TMP_SIZES)
        ui_list_remove(w.size, ui_list_count(w.size) - 1);
    w.custom[0] = '\0';
    const char *v = sm_get(&model, K_SIZE);
    bool on = v == NULL || (v[0] != '\0' && strcmp(v, "0") != 0);
    int idx = DEFAULT_SIZE;
    if (on && v != NULL) {
        idx = stx_tmp_size_index(v);
        if (idx < 0) {
            char t[SM_VALUE_MAX + 12];
            snprintf(w.custom, sizeof w.custom, "%s", v);
            snprintf(t, sizeof t, "Custom (%s)", v);
            ui_list_add(w.size, t, 0);
            idx = STX_TMP_SIZES;
        }
    }
    ui_list_select(w.size, idx, true);
    ui_check_set(w.startup, on);
    update_size_enable();
}

static const char *check(void)
{
    if (ui_check_get(w.startup) && !stx_tmp_size_ok(selected_value()))
        return "The size is from 64K to 4M.";
    return NULL;
}

static void refresh(void)
{
    ace_mount_t m[MOUNTS_MAX];
    int n = ace_fs_mounts(m, MOUNTS_MAX);
    char text[48];
    stx_tmp_status(m, n, text, sizeof text);
    ui_widget_set_text(w.status, text);
    bool present = strcmp(text, "No RAM drive") != 0;
    ui_widget_enable(w.create, !present);
    ui_widget_enable(w.del, present);
}

static void on_tick(int id, void *user)
{
    (void)id; (void)user;
    refresh();
}

static void shown(void)
{
    refresh();
    if (w.timer == 0)
        w.timer = ui_timer(REFRESH_MS, true, on_tick, NULL);
}

static void hidden(void)
{
    if (w.timer != 0) {
        ui_timer_cancel(w.timer);
        w.timer = 0;
    }
}

// ---- Edits ----------------------------------------------------------------------------------------

static void edit_model(void)
{
    sm_set(&model, K_SIZE, ui_check_get(w.startup) ? selected_value() : "0");
    settings_edited();
}

static void on_box(ui_widget *c, int event, void *arg, void *user)
{
    (void)c; (void)event; (void)arg; (void)user;
    update_size_enable();
    edit_model();
}

static void on_size(ui_widget *d, int event, void *arg, void *user)
{
    (void)d; (void)event; (void)arg; (void)user;
    edit_model();
}

// ---- Create now, Delete now --------------------------------------------------------------------------

static void on_create(ui_widget *b, int event, void *arg, void *user)
{
    (void)b; (void)event; (void)arg; (void)user;
    uint32_t bytes;
    int rc = size_parse(selected_value(), &bytes) < 0 ? -1 : ace_fs_ram_create(bytes);
    if (rc < 0) {
        char text[96];
        if (errno == ENOMEM)
            snprintf(text, sizeof text, "Can't create the RAM drive: not enough free memory.");
        else if (errno == EINVAL)
            snprintf(text, sizeof text, "Can't create the RAM drive: the size is from 64K to 4M.");
        else
            snprintf(text, sizeof text, "Can't create the RAM drive: %s.", strerror(errno));
        settings_say(text, UI_MB_ERROR);
    }
    refresh();
}

static bool ask(const char *text)
{
    return ui_message_box_run(settings_window(), "Settings", text,
                              UI_MB_YES_NO | UI_MB_WARNING | UI_MB_DEFAULT2) == UI_ID_YES;
}

static void on_delete(ui_widget *b, int event, void *arg, void *user)
{
    (void)b; (void)event; (void)arg; (void)user;
    if (!ask("Delete the RAM drive? Every file on /tmp is lost."))
        return;
    int rc = ace_fs_ram_delete(false);
    if (rc < 0 && errno == EBUSY) {
        if (!ask("Files are open on /tmp. Close them and delete anyway? "
                 "The programs that hold them get errors.")) {
            refresh();
            return;
        }
        rc = ace_fs_ram_delete(true);
    }
    if (rc < 0) {
        char text[96];
        snprintf(text, sizeof text, "Can't delete the RAM drive: %s.", strerror(errno));
        settings_say(text, UI_MB_ERROR);
    }
    refresh();
}

// ---- Build --------------------------------------------------------------------------------------------

static bool build(ui_widget *box, int width, int height)
{
    (void)height;
    ui_widget *startup = ui_group_new(box, 0, 0, width, 92, "At startup");
    ui_widget *now = ui_group_new(box, 0, 100, width, 80, "Now");
    if (startup == NULL || now == NULL)
        return false;
    w.startup = ui_check_new(startup, 8, 18, 200, 20, "Create at startup");
    ui_label_new(startup, 8, 50, 48, 16, "Size:");
    w.size = ui_dropdown_new(startup, 60, 46, 120, 0);
    ui_label_new(startup, 8, 72, width - 16, 16, "Applies at the next boot");
    w.status = ui_label_new(now, 8, 18, width - 16, 16, "");
    w.create = ui_button_new(now, 8, 46, 100, 24, "Create now");
    w.del = ui_button_new(now, 116, 46, 100, 24, "Delete now");
    if (w.startup == NULL || w.size == NULL || w.status == NULL || w.create == NULL || w.del == NULL)
        return false;
    ui_dropdown_set_rows(w.size, 8);
    for (int i = 0; i < STX_TMP_SIZES; i++)
        ui_list_add(w.size, stx_tmp_sizes[i], i);
    ui_on(w.startup, UI_CHANGED, on_box, NULL);
    ui_on(w.size, UI_CHANGED, on_size, NULL);
    ui_on(w.create, UI_CLICKED, on_create, NULL);
    ui_on(w.del, UI_CLICKED, on_delete, NULL);
    return true;
}

settings_page page_ramdisk = {
    .name = "RAM drive", .model = &model, .build = build, .load = load, .check = check,
    .shown = shown, .hidden = hidden,
};
