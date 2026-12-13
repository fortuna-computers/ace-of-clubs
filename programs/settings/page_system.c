// The System page (task 9.4f-b): the hostname (applied at the next boot) and
// the storage: the mounted volumes, eject and mount of the SD card, which act
// at once and are not part of Apply.
#include <ace/fs.h>
#include <ace/sd.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "settings.h"
#include "settings_text.h"

enum { K_HOSTNAME, K_COUNT };
static sm_key keys[K_COUNT] = { { .section = "wifi", .key = "hostname" } };
static sm_model model = { .ops = &settings_config_ops, .keys = keys, .n = K_COUNT };

#define MOUNTS_MAX 8

static struct {
    ui_widget *hostname, *list, *eject, *mount;
} w;

static void refresh_storage(void)
{
    ace_mount_t m[MOUNTS_MAX];
    int n = ace_fs_mounts(m, MOUNTS_MAX);
    ui_list_clear(w.list);
    bool card_mounted = false;
    for (int i = 0; i < n; i++) {
        char row[64];
        stx_storage_row(&m[i], row, sizeof row);
        ui_list_add(w.list, row, i);
        card_mounted |= m[i].slot >= 0;
    }
    if (n <= 0)
        ui_list_add(w.list, "No volumes", -1);
    ui_widget_enable(w.eject, card_mounted);
    ui_widget_enable(w.mount, !card_mounted && ace_sd_present());
}

static void load(void)
{
    const char *h = sm_get(&model, K_HOSTNAME);
    ui_widget_set_text(w.hostname, h != NULL ? h : "");
    refresh_storage();
}

static void shown(void)
{
    refresh_storage();
}

static const char *check(void)
{
    if (!stx_hostname_ok(ui_widget_text(w.hostname)))
        return "The hostname has 1 to 32 letters, digits or '-', and doesn't start or end with '-'.";
    return NULL;
}

static void on_hostname(ui_widget *f, int event, void *arg, void *user)
{
    (void)event; (void)arg; (void)user;
    sm_set(&model, K_HOSTNAME, ui_widget_text(f));
    settings_edited();
}

static void on_eject(ui_widget *b, int event, void *arg, void *user)
{
    (void)b; (void)event; (void)arg; (void)user;
    if (ace_fs_eject(false) < 0) {
        char text[96];
        if (errno == EBUSY)
            snprintf(text, sizeof text, "%d files are open on the SD card; close them first.",
                     ace_fs_open_files());
        else
            snprintf(text, sizeof text, "Can't eject the SD card: %s", strerror(errno));
        settings_say(text, UI_MB_WARNING);
    }
    refresh_storage();
}

static void on_mount(ui_widget *b, int event, void *arg, void *user)
{
    (void)b; (void)event; (void)arg; (void)user;
    if (ace_fs_mount() < 0) {
        char text[96];
        snprintf(text, sizeof text, "Can't mount the SD card: %s",
                 errno == ENODEV ? "no card" : errno == EINVAL ? "no FAT partition" : strerror(errno));
        settings_say(text, UI_MB_ERROR);
    }
    refresh_storage();
}

static bool build(ui_widget *box, int width, int height)
{
    (void)height;
    ui_label_new(box, 0, 3, 80, 16, "Hostname:");
    w.hostname = ui_field_new(box, 84, 0, 200, 0);
    ui_label_new(box, 84, 26, width - 84, 16, "Applies at the next boot");
    ui_widget *group = ui_group_new(box, 0, 54, width, 148, "Storage");
    if (w.hostname == NULL || group == NULL)
        return false;
    w.list = ui_list_new(group, 8, 18, width - 16, 82, 0);
    w.eject = ui_button_new(group, 8, 114, 100, 24, "Eject SD");
    w.mount = ui_button_new(group, 116, 114, 100, 24, "Mount SD");
    if (w.list == NULL || w.eject == NULL || w.mount == NULL)
        return false;
    ui_field_set_max_length(w.hostname, 32);
    ui_on(w.hostname, UI_CHANGED, on_hostname, NULL);
    ui_on(w.eject, UI_CLICKED, on_eject, NULL);
    ui_on(w.mount, UI_CLICKED, on_mount, NULL);
    return true;
}

settings_page page_system = {
    .name = "System", .model = &model, .build = build, .load = load, .check = check, .shown = shown,
};
