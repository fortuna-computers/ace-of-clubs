// ide_tabs.c -- the open files: the tab strip in the split's right pane, one
// code editor per tab under it (only the selected one shown), loading,
// saving and closing. The tab's data is its ide_file.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <sys/stat.h>

#include <ace/config.h>

#include "ide.h"
#include "ui_font.h"
#include "ui_view.h"
#include "ide_util.h"
#include <path_util.h>

static struct {
    int w, h;          // the pages' size, below the strip
    int strip_h;
} lay;

static ide_file *file_at(int index)
{
    return (ide_file *)ui_tabs_data(app.tabs, index);
}

static const char *language(ide_kind k)
{
    switch (k) {
    case IDE_KIND_LUA: return "lua";
    case IDE_KIND_TEAL: return "teal";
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

// Only an editor page has unsaved changes (the other views are read-only).
static bool modified(ide_file *f)
{
    return f->view == IDE_VIEW_EDITOR && ui_code_modified(f->page);
}

void ide_tab_sync(ide_file *f)
{
    int i = ui_tabs_find(app.tabs, (intptr_t)f);
    if (i >= 0)
        ui_tabs_set_modified(app.tabs, i, modified(f));
    ide_refresh();
}

// The editor settings on one code editor. all: set every syntax color, even the unset ones
// (to put a class back to its default); a new page needs only the ones the user chose.
static void style_editor(ui_widget *page, bool all)
{
    const ide_conf *c = &app.conf;
    unsigned opts = (c->line_numbers ? 0 : UI_CODE_NO_LINE_NUMBERS) | (c->auto_indent ? 0 : UI_CODE_NO_AUTO_INDENT)
                  | (c->brackets ? 0 : UI_CODE_NO_BRACKETS) | (c->folding ? 0 : UI_CODE_NO_FOLDING);
    int slot = ui_font_load(c->font);   // a font that does not load shows as font 0 (logged)
    if (ui_widget_set_font(page, slot >= 0 ? slot : 0) != 0 || ui_code_set_tabs(page, c->tab_width, c->tab_spaces) != 0
        || ui_code_set_options(page, opts) != 0 || ui_code_set_vi(page, c->vi) != 0)
        fprintf(stderr, "ide: can't set the editor's settings: %s\n", strerror(errno));
    for (int i = 0; i < IDE_CONF_CLASSES; i++)
        if (c->color[i] >= 0)
            ui_code_set_class_color(page, (ui_code_class)i, c->color[i]);
        else if (all)
            ui_code_set_class_color(page, (ui_code_class)i, ide_conf_default_color(i));
}

void ide_tabs_apply_conf(void)
{
    for (int i = 0; i < ui_tabs_count(app.tabs); i++)
        if (file_at(i)->view == IDE_VIEW_EDITOR)
            style_editor(file_at(i)->page, true);
}

static void on_editor(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)arg;
    switch (event) {
    case UI_CHANGED: ide_tab_sync(user); break;
    case UI_CODE_CURSOR:
    case UI_CODE_VI_STATUS: ide_refresh(); break;
    case UI_CODE_CTRL_CLICK: ide_def_goto(user, *(const ui_code_pos *)arg); break;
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

// The file's mtime and size now, kept to notice a change made by git.
static void stamp(ide_file *f)
{
    struct stat st;
    if (stat(f->path, &st) == 0) {
        f->mtime = st.st_mtime;
        f->size = st.st_size;
    }
}

static void select_index(int i)
{
    ui_tabs_select(app.tabs, i);
    show_selected();
}

// Markdown asks (or the setting says): IDE_VIEW_MD, IDE_VIEW_EDITOR, or -1 when cancelled.
static int md_choice(const char *path, bool ask)
{
    if (app.conf.md_open == IDE_MD_VIEWER)
        return IDE_VIEW_MD;
    if (app.conf.md_open == IDE_MD_EDITOR || !ask)
        return IDE_VIEW_EDITOR;
    char q[IDE_PATH_MAX + 64];
    snprintf(q, sizeof q, "Open %s in the viewer? (No: the editor)", path_base(path));
    switch (ui_message_box_run(app.win, "IDE", q, UI_MB_YES_NO_CANCEL | UI_MB_QUESTION)) {
    case UI_ID_YES: return IDE_VIEW_MD;
    case UI_ID_NO: return IDE_VIEW_EDITOR;
    default: return -1;
    }
}

// A link in a Markdown viewer: "#anchor" scrolls, a local .md file opens in a viewer tab,
// anything else is ignored.
static void on_md(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    ide_file *f = user;
    const char *target = ((const ui_view_link *)arg)->target;
    if (target[0] == '#') {
        ui_view_scroll_to_anchor(w, target + 1);
        return;
    }
    char p[IDE_PATH_MAX];
    struct stat st;
    if (ide_md_link_path(f->path, target, p, sizeof p) != 0)
        return;
    if (stat(p, &st) != 0)
        fprintf(stderr, "ide: link %s (from %s): %s\n", p, f->path, strerror(errno));
    else
        ide_tab_open_as(p, IDE_VIEW_MD);
}

static void on_hex(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    ide_refresh();
}

// The page for a view, in pane 1 at the pages' place; NULL and errno on failure.
// text is the file's UTF-8 (for the editor and the viewer), raw its bytes (the hex view).
static ui_widget *make_page(ide_file *f, const char *text, const char *raw, size_t len)
{
    ui_widget *parent = app.content;
    ui_widget *page = NULL;
    switch (f->view) {
    case IDE_VIEW_EDITOR:
        page = ui_code_new(parent, 0, lay.strip_h, lay.w, lay.h, 0);
        if (page != NULL && ui_widget_set_text(page, text) != 0)
            goto fail;
        ui_code_set_language(page, language(f->kind));
        ui_on(page, UI_CHANGED, on_editor, f);
        ui_on(page, UI_CODE_CURSOR, on_editor, f);
        ui_on(page, UI_CODE_VI_STATUS, on_editor, f);
        style_editor(page, false);
        ui_on(page, UI_CODE_FIND, on_editor, f);
        ui_on(page, UI_CODE_CTRL_CLICK, on_editor, f);
        ui_on(page, UI_CODE_REPLACE, on_editor, f);
        break;
    case IDE_VIEW_MD:
        page = ui_view_new(parent, 0, lay.strip_h, lay.w, lay.h, 0);
        if (page != NULL && ui_view_set_markdown(page, text, strlen(text)) != 0)
            goto fail;
        ui_on(page, UI_LINK, on_md, f);
        break;
    case IDE_VIEW_HEX:
        page = ui_hex_new(parent, 0, lay.strip_h, lay.w, lay.h);
        if (page != NULL && (ui_hex_set_data(page, raw, len) != 0 || ui_hex_set_readonly(page, true) != 0))
            goto fail;
        ui_on(page, UI_HEX_CURSOR, on_hex, f);
        break;
    }
    return page;
fail: {
        int err = errno;
        ui_widget_destroy(page);
        errno = err;
        return NULL;
    }
}

// want: a view for a Markdown file, or -1 for the setting; ask: may the setting ask.
static void open_file(const char *path, int want, bool ask)
{
    int n = ui_tabs_count(app.tabs);
    for (int i = 0; i < n; i++)
        if (strcmp(file_at(i)->path, path) == 0 && (want < 0 || (int)file_at(i)->view == want)) {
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
    int view = IDE_VIEW_EDITOR;
    if (kind == IDE_KIND_BINARY) {
        view = IDE_VIEW_HEX;
    } else if (kind == IDE_KIND_MARKDOWN) {
        view = want >= 0 ? want : md_choice(path, ask);
        if (view < 0) {
            free(raw);
            return;
        }
    }
    size_t bad = 0;
    char *text = NULL;
    if (view != IDE_VIEW_HEX && (text = ide_text_fix(raw, len, &bad)) == NULL) {
        free(raw);
        ide_error("open", path, ENOMEM);
        return;
    }
    ide_file *f = calloc(1, sizeof *f);
    ui_widget *page = NULL;
    if (f != NULL) {
        snprintf(f->path, sizeof f->path, "%s", path);
        f->kind = kind;
        f->view = (ide_view)view;
        errno = 0;
        page = make_page(f, text, raw, len);
    }
    int err = errno != 0 ? errno : ENOMEM;
    free(raw);
    free(text);
    if (page == NULL) {
        free(f);
        ide_error("open", path, err);
        return;
    }
    f->page = page;
    stamp(f);
    ui_widget_show(page, false);
    int i = ui_tabs_add(app.tabs, path_base(path), (intptr_t)f);
    if (i < 0) {
        err = errno;
        ui_widget_destroy(page);
        free(f);
        ide_error("open", path, err);
        return;
    }
    ui_tabs_set_closable(app.tabs, i, true);
    rename_tabs();
    select_index(i);
    if (bad > 0 && view == IDE_VIEW_EDITOR) {
        char t[IDE_PATH_MAX + 128];
        snprintf(t, sizeof t, "%s: %zu byte%s that %s not UTF-8 became \xEF\xBF\xBD; saving keeps that.",
                 path, bad, bad == 1 ? "" : "s", bad == 1 ? "was" : "were");
        ui_message_box_run(app.win, "IDE", t, UI_MB_OK | UI_MB_WARNING);
    }
}

void ide_tab_open(const char *path) { open_file(path, -1, true); }
void ide_tab_open_quiet(const char *path) { open_file(path, -1, false); }
void ide_tab_open_as(const char *path, ide_view view) { open_file(path, (int)view, false); }

bool ide_tab_save(ide_file *f)
{
    if (f->view != IDE_VIEW_EDITOR)
        return true;
    size_t len;
    char *text = ui_code_text(f->page, &len);
    if (text == NULL) {
        ide_error("save", f->path, errno);
        return false;
    }
    // In place (truncate and write), not temp + rename: rename removes the target first, so it is
    // no safer. A full card leaves the file cut short; the error box below says so.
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
    stamp(f);
    ui_code_set_modified(f->page, false);
    ide_def_invalidate();
    ide_tab_sync(f);
    return true;
}

bool ide_tab_save_all(void)
{
    int n = ui_tabs_count(app.tabs);
    bool ok = true;
    for (int i = 0; i < n; i++)
        if (modified(file_at(i)))
            ok = ide_tab_save(file_at(i)) && ok;
    return ok;
}

// Yes saved (or not modified), No dropped: true; Cancel or a failed save: false.
static bool may_drop(ide_file *f)
{
    if (!modified(f))
        return true;
    int i = ui_tabs_find(app.tabs, (intptr_t)f);
    select_index(i);
    char q[IDE_PATH_MAX + 32];
    snprintf(q, sizeof q, "Save changes to %s?", path_base(f->path));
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
    ide_def_invalidate();   // definitions may have moved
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
        if (k != f->kind && f->view == IDE_VIEW_EDITOR) {
            f->kind = k;
            ui_code_set_language(f->page, language(k));
        }
    }
    rename_tabs();
    ide_refresh();
}

void ide_tab_deleted(const char *path)
{
    ide_def_invalidate();   // definitions may have moved
    for (int i = ui_tabs_count(app.tabs) - 1; i >= 0; i--)   // an editor and a viewer may share it
        if (strcmp(file_at(i)->path, path) == 0)
            remove_tab(i);
}

void ide_tab_drop_all(void)
{
    for (int i = ui_tabs_count(app.tabs) - 1; i >= 0; i--)
        remove_tab(i);
}

ide_file *ide_tab_editor(void)
{
    ide_file *f = ide_tab_current();
    return f != NULL && f->view == IDE_VIEW_EDITOR ? f : NULL;
}

int ide_tab_count(void) { return ui_tabs_count(app.tabs); }
ide_file *ide_tab_at(int index) { return file_at(index); }
int ide_tab_selected(void) { return ui_tabs_selected(app.tabs); }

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

// Load f's file again into its page (a clean tab: git changed the file). 0, or -1 and errno.
static int reload(ide_file *f)
{
    char *raw;
    size_t len;
    if (read_file(f->path, &raw, &len) != 0)
        return -1;
    int r = 0;
    if (f->view == IDE_VIEW_HEX) {
        r = ui_hex_set_data(f->page, raw, len);
    } else {
        size_t bad = 0;
        char *text = ide_text_fix(raw, len, &bad);
        if (text == NULL) {
            free(raw);
            errno = ENOMEM;
            return -1;
        }
        if (f->view == IDE_VIEW_MD) {
            r = ui_view_set_markdown(f->page, text, strlen(text));
        } else {
            ui_code_pos p = { 0, 0 };
            ui_code_cursor(f->page, &p);
            r = ui_widget_set_text(f->page, text);
            if (r == 0) {
                int lines = ui_code_line_count(f->page);
                ui_code_set_cursor(f->page, (ui_code_pos){ p.line < lines ? p.line : lines - 1, 0 });
                ui_code_set_modified(f->page, false);
            }
        }
        free(text);
    }
    free(raw);
    return r;
}

void ide_tabs_reload_changed(void)
{
    ide_def_invalidate();   // definitions may have moved
    int n = ui_tabs_count(app.tabs);
    for (int i = 0; i < n; i++) {
        ide_file *f = file_at(i);
        struct stat st;
        if (modified(f) || stat(f->path, &st) != 0)
            continue;   // a modified tab is never overwritten; a deleted file keeps its tab
        if (st.st_mtime == f->mtime && st.st_size == f->size)
            continue;
        if (reload(f) != 0) {
            ide_error("reload", f->path, errno);
            continue;
        }
        stamp(f);
        fprintf(stderr, "ide: reloaded %s (changed on disk)\n", f->path);
        ui_tabs_set_modified(app.tabs, i, false);
    }
    ide_refresh();
}
