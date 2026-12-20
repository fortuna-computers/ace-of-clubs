// Host tests for the text theme dialog (sdk/ui/ui_themedlg.c, ui_themeedit.c, task 18.7.1c)
// against the fake window manager, on scratch theme folders. Run with `make test`.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ace/config.h"
#include "fake_backend.h"
#include "ui.h"
#include "ui_internal.h"
#include "ui_view.h"
#include "view_themedlg.h"

#define HID_DOWN 0x51

// A tiny stand-in for the system's settings: one value, <prog>.text_theme.
static char setting[64];
int ace_config_get(const char *section, const char *key, const char *dflt, char *buf, size_t size)
{
    (void)section, (void)key;
    snprintf(buf, size, "%s", setting[0] ? setting : dflt);
    return 0;
}
int ace_config_set(const char *section, const char *key, const char *value)
{
    (void)section, (void)key;
    snprintf(setting, sizeof setting, "%s", value);
    return 0;
}

static char root[64], sysd[96], sdd[96];

static void put(const char *dir, const char *name, const char *text)
{
    char path[160];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "w");
    assert(f != NULL);
    fputs(text, f);
    fclose(f);
}

static bool have_file(const char *name)
{
    char path[160];
    snprintf(path, sizeof path, "%s/%s", sdd, name);
    return access(path, F_OK) == 0;
}

static ui_window *setup(void)
{
    char cmd[200];
    snprintf(cmd, sizeof cmd, "rm -rf %s", root);
    assert(system(cmd) == 0);
    snprintf(sysd, sizeof sysd, "%s/sys", root);
    snprintf(sdd, sizeof sdd, "%s/sd/etc/textthemes", root);
    assert(mkdir(root, 0777) == 0 && mkdir(sysd, 0777) == 0);
    put(sysd, "light.conf", "[text]\nbg = 15\nfg = 0\n");
    put(sysd, "dark.conf", "[text]\nbg = 0\nfg = 15\n");
    ui__theme_set_dirs(sysd, sdd);
    setting[0] = '\0';
    fake_reset();
    assert(ui_init() == 0);
    ui_window *win = ui_window_new("Owner", 300, 200, 0);
    assert(win != NULL && ui_dispatch() == 0);
    fake_clear();
    return win;
}

static void click(ui_widget *w)
{
    int x, y, cw, ch;
    ui_widget_rect(w, &x, &y, &cw, &ch);
    int id = ui_window_id(ui__root(w));
    fake_press(id, UI_BUTTON_LEFT, x + cw / 2, y + ch / 2, true);
    fake_press(id, UI_BUTTON_LEFT, x + cw / 2, y + ch / 2, false);
    assert(ui_dispatch() == 0);
}

static void key(ui_window *dlg, int hid)
{
    int id = ui_window_id(dlg);
    fake_key(id, hid, 0, 0, true);
    fake_key(id, hid, 0, 0, false);
    assert(ui_dispatch() == 0);
}

static ui_widget *button(ui_widget *dlg, const char *label)
{
    for (ui_widget *c = dlg->first; c != NULL; c = c->next)
        if ((c->flags & UI_FOCUSABLE) && strcmp(ui_widget_text(c), label) == 0)
            return c;
    return NULL;
}

// The newest open dialog that has a button with this label.
static ui_window *dialog_with(const char *label)
{
    ui_window *found = NULL;
    for (ui_widget *r = ui_g.windows; r != NULL; r = r->win->next)
        if (r->win->dialog && !r->win->ended && !r->dying && button(r, label) != NULL)
            found = r;
    assert(found != NULL);
    return found;
}

static void test_int(void)
{
    int v = -5;
    assert(ui__theme_int("0", 0, 32, &v) == 0 && v == 0);
    assert(ui__theme_int(" 32 ", 0, 32, &v) == 0 && v == 32);
    assert(ui__theme_int("33", 0, 32, &v) == -1 && v == 32);
    assert(ui__theme_int("", 0, 8, &v) == -1);
    assert(ui__theme_int("-1", 0, 8, &v) == -1);
    assert(ui__theme_int("1x", 0, 8, &v) == -1);
    assert(ui__theme_int("99999999999999", 0, 8, &v) == -1);
    assert(ui__theme_int(NULL, 0, 8, &v) == -1);
}

static void cancel_it(int id, void *user)
{
    (void)id, (void)user;
    ui_window *d = dialog_with("Cancel");
    assert(ui_widget_enabled(button(d, "OK")) && !ui_widget_enabled(button(d, "Delete")));
    key(d, HID_DOWN);   // dark: picked, but Cancel drops it
    click(button(d, "Cancel"));
}

static void pick_and_ok(int id, void *user)
{
    (void)id, (void)user;
    ui_window *d = dialog_with("OK");
    key(d, HID_DOWN);
    click(button(d, "OK"));
}

static void test_pick(void)
{
    ui_window *win = setup();
    ui_text_theme t = { .bg = 7 };
    ui_timer(10, false, cancel_it, NULL);
    assert(ui_theme_dialog_run(win, "prog", "light", &t) == UI_ID_CANCEL);
    assert(t.bg == 7 && setting[0] == '\0');

    // Rows are sorted: dark, light. The start is light; Down would go past it, so go up first.
    setting[0] = '\0';
    ui_timer(10, false, pick_and_ok, NULL);
    assert(ui_theme_dialog_run(win, "prog", "dark", &t) == UI_ID_OK);   // starts on dark, Down: light
    assert(strcmp(t.name, "light") == 0 && t.bg == 15 && strcmp(setting, "light") == 0);

    errno = 0;
    assert(ui_theme_dialog_run(win, "bad prog", "light", &t) == -1 && errno == EINVAL);
    ui_exit();
}

static void answer_name(int id, void *user)
{
    (void)id;
    ui_window *box = dialog_with("OK");
    ui_widget *field = ui__box_tag_field(box);
    assert(field != NULL);
    ui_widget_set_text(field, user);
    click(button(box, "OK"));
}

static void answer_ok_box(int id, void *user)
{
    (void)id, (void)user;
    ui_window *box = dialog_with("OK");
    click(button(box, "OK"));
}

static void answer_yes(int id, void *user)
{
    (void)id, (void)user;
    click(button(dialog_with("Yes"), "Yes"));
}

static void save_as_then_delete(int id, void *user)
{
    (void)id, (void)user;
    ui_window *d = dialog_with("Save as...");
    ui_timer(10, false, answer_name, "mine");
    click(button(d, "Save as..."));
    assert(have_file("mine.conf"));
    assert(ui_widget_enabled(button(d, "Delete")));   // the new theme is selected and yours

    ui_timer(10, false, answer_yes, NULL);
    click(button(d, "Delete"));
    assert(!have_file("mine.conf") && !ui_widget_enabled(button(d, "Delete")));
    click(button(d, "Cancel"));
}

static void test_save_as_delete(void)
{
    ui_window *win = setup();
    ui_timer(10, false, save_as_then_delete, NULL);
    assert(ui_theme_dialog_run(win, "prog", "dark", NULL) == UI_ID_CANCEL);
    ui_exit();
}

// The editor: Edit... on a built-in theme leaves only Save as... (Save is disabled); a bad
// number is refused, a good one is saved with the new name.
static void edit_save(int id, void *user)
{
    (void)id, (void)user;
    ui_window *ed = dialog_with("Save");
    assert(!ui_widget_enabled(button(ed, "Save")) && ui_widget_enabled(button(ed, "Save as...")));
    ui_widget *margin = NULL;
    for (ui_widget *c = ed->first; c != NULL; c = c->next)
        if (margin == NULL && (c->flags & UI_FOCUSABLE) && strcmp(ui_widget_text(c), "4") == 0)
            margin = c;
    assert(margin != NULL);
    ui_widget_set_text(margin, "40");
    ui_timer(10, false, answer_ok_box, NULL);   // "Margin is a number from 0 to 32..."
    click(button(ed, "Save as..."));
    assert(!have_file("ed.conf"));
    ui_widget_set_text(margin, "9");
    ui_timer(10, false, answer_name, "ed");
    click(button(ed, "Save as..."));   // saves and ends the editor
}

static void open_editor(int id, void *user)
{
    (void)id, (void)user;
    ui_window *d = dialog_with("Edit...");
    ui_timer(10, false, edit_save, NULL);
    click(button(d, "Edit..."));
    assert(have_file("ed.conf"));
    click(button(d, "Cancel"));
}

static void test_edit(void)
{
    ui_window *win = setup();
    ui_timer(10, false, open_editor, NULL);
    assert(ui_theme_dialog_run(win, "prog", "light", NULL) == UI_ID_CANCEL);
    ui_text_theme t;
    assert(ui_theme_load("ed", &t) == 0 && t.margin == 9 && t.bg == 15);
    ui_exit();
}

int main(void)
{
    snprintf(root, sizeof root, "/tmp/ace-test-themedlg-%d", (int)getpid());
    test_int();
    test_pick();
    test_save_as_delete();
    test_edit();
    char cmd[200];
    snprintf(cmd, sizeof cmd, "rm -rf %s", root);
    assert(system(cmd) == 0);
    puts("test_ui_themedlg: ok");
    return 0;
}
