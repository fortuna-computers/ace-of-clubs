// ide_tabs.c -- the open files: the tab strip in the split's right pane, one
// code editor per tab under it (only the selected one shown), loading,
// saving and closing. The tab's data is its ide_file.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ide.h"
#include "ide_util.h"

static struct {
    int w, h;          // the pages' size, below the strip
    int strip_h;
} lay;

static ide_file *file_at(int index)
{
    return (ide_file *)ui_tabs_data(app.tabs, index);
}

static const char *base_name(const char *p)
{
    const char *s = strrchr(p, '/');
    return s != NULL ? s + 1 : p;
}

static const char *language(ide_kind k)
{
    switch (k) {
    case IDE_KIND_LUA: return "lua";
    case IDE_KIND_C: return "c";
    case IDE_KIND_MARKDOWN: return "markdown";   // the editor until 9.5e3's viewer choice
    default: return NULL;
    }
}

// Every tab's text: its file name, or "name - parent/" for two of the same name.
static void rename_tabs(void)
{
    int n = ui_tabs_count(app.tabs);
    if (n <= 0)
        return;
    const char **paths = malloc((size_t)n * sizeof *paths);
    if (paths == NULL)
        return;
    for (int i = 0; i < n; i++)
        paths[i] = file_at(i)->path;
    for (int i = 0; i < n; i++) {
        char t[IDE_PATH_MAX + 8];
        ide_tab_name(paths, n, i, t, sizeof t);
        if (strcmp(t, ui_tabs_text(app.tabs, i)) != 0)
            ui_tabs_set_text(app.tabs, i, t);
    }
    free(paths);
}

// Show the selected tab's page, hide the others, focus it.
static void show_selected(void)
{
    int sel = ui_tabs_selected(app.tabs), n = ui_tabs_count(app.tabs);
    for (int i = 0; i < n; i++)
        ui_widget_show(file_at(i)->page, i == sel);
    if (sel >= 0)
        ui_widget_focus(file_at(sel)->page);
    ide_refresh();
}

void ide_tabs_layout(int w, int h)
{
    lay.strip_h = ui_tabs_height(0);
    lay.w = w > 16 ? w : 16;
    lay.h = h - lay.strip_h > 16 ? h - lay.strip_h : 16;
    ui_widget_move(app.tabs, 0, 0, lay.w, lay.strip_h);
    int n = ui_tabs_count(app.tabs);
    for (int i = 0; i < n; i++)
        ui_widget_move(file_at(i)->page, 0, lay.strip_h, lay.w, lay.h);
}

ide_file *ide_tab_current(void)
{
    int sel = ui_tabs_selected(app.tabs);
    return sel >= 0 ? file_at(sel) : NULL;
}

void ide_tab_sync(ide_file *f)
{
    int i = ui_tabs_find(app.tabs, (intptr_t)f);
    if (i >= 0)
        ui_tabs_set_modified(app.tabs, i, ui_code_modified(f->page));
    ide_refresh();
}

static void on_editor(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)arg;
    switch (event) {
    case UI_CHANGED: ide_tab_sync(user); break;
    case UI_CODE_CURSOR: ide_refresh(); break;
    case UI_CODE_FIND: ide_find_open(false); break;
    case UI_CODE_REPLACE: ide_find_open(true); break;
    }
}

// The whole file, NUL-ended, in *out; -1 and errno.
static int read_file(const char *path, char **out, size_t *len)
{
    FILE *fp = fopen(path, "rb");
    if (fp == NULL)
        return -1;
    size_t cap = 4096, n = 0;
    char *buf = malloc(cap + 1);
    while (buf != NULL) {
        size_t got = fread(buf + n, 1, cap - n, fp);
        n += got;
        if (n < cap) {
            if (ferror(fp)) {
                free(buf);
                buf = NULL;
                errno = EIO;
            }
            break;
        }
        char *nb = realloc(buf, cap * 2 + 1);
        if (nb == NULL) {
            free(buf);
            buf = NULL;
            errno = ENOMEM;
            break;
        }
        buf = nb;
        cap *= 2;
    }
    fclose(fp);
    if (buf == NULL)
        return -1;
    buf[n] = '\0';
    *out = buf;
    *len = n;
    return 0;
}

static void select_index(int i)
{
    ui_tabs_select(app.tabs, i);
    show_selected();
}

void ide_tab_open(const char *path)
{
    int n = ui_tabs_count(app.tabs);
    for (int i = 0; i < n; i++)
        if (strcmp(file_at(i)->path, path) == 0) {
            select_index(i);
            return;
        }
    if (strlen(path) >= IDE_PATH_MAX) {
        ide_error("open", path, ENAMETOOLONG);
        return;
    }
    char *raw;
    size_t len;
    if (read_file(path, &raw, &len) != 0) {
        ide_error("open", path, errno);
        return;
    }
    ide_kind kind = ide_file_kind(path, raw, len < IDE_KIND_HEAD ? len : IDE_KIND_HEAD);
    if (kind == IDE_KIND_BINARY) {
        free(raw);
        char t[IDE_PATH_MAX + 64];
        snprintf(t, sizeof t, "%s is a binary file: the IDE doesn't open those yet.", path);
        ui_message_box_run(app.win, "IDE", t, UI_MB_OK | UI_MB_INFO);
        return;
    }
    size_t bad;
    char *text = ide_text_fix(raw, len, &bad);
    free(raw);
    ide_file *f = calloc(1, sizeof *f);
    ui_widget *page = text != NULL && f != NULL
                      ? ui_code_new(ui_split_pane(app.split, 1), 0, lay.strip_h, lay.w, lay.h, 0) : NULL;
    if (page == NULL || ui_widget_set_text(page, text) != 0) {
        int err = errno != 0 ? errno : ENOMEM;
        if (page != NULL)
            ui_widget_destroy(page);
        free(text);
        free(f);
        ide_error("open", path, err);
        return;
    }
    free(text);
    snprintf(f->path, sizeof f->path, "%s", path);
    f->kind = kind;
    f->page = page;
    ui_code_set_language(page, language(kind));
    ui_widget_show(page, false);
    ui_on(page, UI_CHANGED, on_editor, f);
    ui_on(page, UI_CODE_CURSOR, on_editor, f);
    ui_on(page, UI_CODE_FIND, on_editor, f);
    ui_on(page, UI_CODE_REPLACE, on_editor, f);
    int i = ui_tabs_add(app.tabs, base_name(path), (intptr_t)f);
    if (i < 0) {
        ui_widget_destroy(page);
        free(f);
        ide_error("open", path, errno);
        return;
    }
    ui_tabs_set_closable(app.tabs, i, true);
    rename_tabs();
    select_index(i);
    if (bad > 0) {
        char t[IDE_PATH_MAX + 128];
        snprintf(t, sizeof t, "%s: %zu byte%s that %s not UTF-8 became \xEF\xBF\xBD; saving keeps that.",
                 path, bad, bad == 1 ? "" : "s", bad == 1 ? "was" : "were");
        ui_message_box_run(app.win, "IDE", t, UI_MB_OK | UI_MB_WARNING);
    }
}

bool ide_tab_save(ide_file *f)
{
    size_t len;
    char *text = ui_code_text(f->page, &len);
    if (text == NULL) {
        ide_error("save", f->path, errno);
        return false;
    }
    // In place (truncate and write): FatFs can't rename over a file.
    FILE *fp = fopen(f->path, "wb");
    int err = 0;
    if (fp == NULL)
        err = errno;
    else {
        if (fwrite(text, 1, len, fp) != len)
            err = errno != 0 ? errno : EIO;
        if (fclose(fp) != 0 && err == 0)
            err = errno;
    }
    free(text);
    if (err != 0) {
        ide_error("save", f->path, err);
        return false;
    }
    ui_code_set_modified(f->page, false);
    ide_tab_sync(f);
    return true;
}

bool ide_tab_save_all(void)
{
    int n = ui_tabs_count(app.tabs);
    bool ok = true;
    for (int i = 0; i < n; i++)
        if (ui_code_modified(file_at(i)->page))
            ok = ide_tab_save(file_at(i)) && ok;
    return ok;
}

// Yes saved (or not modified), No dropped: true; Cancel or a failed save: false.
static bool may_drop(ide_file *f)
{
    if (!ui_code_modified(f->page))
        return true;
    int i = ui_tabs_find(app.tabs, (intptr_t)f);
    select_index(i);
    char q[IDE_PATH_MAX + 32];
    snprintf(q, sizeof q, "Save changes to %s?", base_name(f->path));
    switch (ui_message_box_run(app.win, "IDE", q, UI_MB_YES_NO_CANCEL | UI_MB_QUESTION)) {
    case UI_ID_YES: return ide_tab_save(f);
    case UI_ID_NO: return true;
    default: return false;
    }
}

static void remove_tab(int index)
{
    ide_file *f = file_at(index);
    ui_tabs_remove(app.tabs, index);
    ui_widget_destroy(f->page);
    free(f);
    rename_tabs();
    show_selected();
}

bool ide_tab_close(int index)
{
    if (index < 0 || index >= ui_tabs_count(app.tabs))
        return false;
    ide_file *f = file_at(index);
    if (!may_drop(f))
        return false;
    remove_tab(ui_tabs_find(app.tabs, (intptr_t)f));
    return true;
}

bool ide_tab_close_all(void)
{
    int n = ui_tabs_count(app.tabs);
    for (int i = 0; i < n; i++)
        if (!may_drop(file_at(i)))
            return false;
    return true;
}

void ide_tab_step(int delta)
{
    int n = ui_tabs_count(app.tabs);
    if (n > 0)
        select_index(((ui_tabs_selected(app.tabs) + delta) % n + n) % n);
}

void ide_tab_renamed(const char *from, const char *to)
{
    size_t fl = strlen(from);
    int n = ui_tabs_count(app.tabs);
    for (int i = 0; i < n; i++) {
        ide_file *f = file_at(i);
        if (strncmp(f->path, from, fl) != 0 || (f->path[fl] != '\0' && f->path[fl] != '/'))
            continue;
        char np[IDE_PATH_MAX];
        if ((size_t)snprintf(np, sizeof np, "%s%s", to, f->path + fl) >= sizeof np) {
            fprintf(stderr, "ide: %s renamed, but the new path is too long for its tab\n", f->path);
            continue;
        }
        strcpy(f->path, np);
        ide_kind k = ide_file_kind(np, "", 0);   // by the new extension
        if (k != f->kind) {
            f->kind = k;
            ui_code_set_language(f->page, language(k));
        }
    }
    rename_tabs();
    ide_refresh();
}

void ide_tab_deleted(const char *path)
{
    int n = ui_tabs_count(app.tabs);
    for (int i = 0; i < n; i++)
        if (strcmp(file_at(i)->path, path) == 0) {
            remove_tab(i);
            return;
        }
}

static void on_tabs(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)user;
    if (event == UI_TAB_CLOSE)
        ide_tab_close(*(int *)arg);
    else
        show_selected();
}

void ide_tabs_init(void)
{
    lay.strip_h = ui_tabs_height(0);
    ui_on(app.tabs, UI_CHANGED, on_tabs, NULL);
    ui_on(app.tabs, UI_TAB_CLOSE, on_tabs, NULL);
}
