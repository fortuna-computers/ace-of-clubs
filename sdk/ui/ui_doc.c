// ui_doc.h: the file document of a one-window editor.
#include "ui_doc.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

static void update_title(ui_doc *d)
{
    char t[sizeof d->title];
    snprintf(t, sizeof t, "%s%s - %s", d->modified ? "*" : "", ui_doc_name(d), d->app);
    if (strcmp(t, d->title) != 0) {
        strcpy(d->title, t);
        ui_window_set_title(d->win, t);
    }
}

void ui_doc_init(ui_doc *d, ui_window *win, const char *app, const char *filter,
                 ui_doc_io load, ui_doc_io save, void *user)
{
    memset(d, 0, sizeof *d);
    d->win = win;
    d->app = app;
    d->filter = filter;
    d->load = load;
    d->save = save;
    d->user = user;
}

const char *ui_doc_name(const ui_doc *d)
{
    if (d->path[0] == '\0')
        return "Untitled";
    const char *s = strrchr(d->path, '/');
    return s != NULL && s[1] != '\0' ? s + 1 : d->path;
}

void ui_doc_set_path(ui_doc *d, const char *path)
{
    if (path != d->path)   // Save writes to the document's own path
        snprintf(d->path, sizeof d->path, "%s", path);
    d->modified = false;
    update_title(d);
}

void ui_doc_set_modified(ui_doc *d, bool modified)
{
    d->modified = modified;
    update_title(d);
}

void ui_doc_say(ui_doc *d, const char *text, unsigned flags)
{
    ui_message_box_run(d->win, d->app, text, UI_MB_OK | flags);
}

// "Can't <what> PATH: ERR" with the callback's message, or strerror(errno) without one.
static void report(ui_doc *d, const char *what, const char *path, const char *err, int e)
{
    char text[500];
    snprintf(text, sizeof text, "Can't %s %s: %s", what, path, err[0] != '\0' ? err : strerror(e));
    ui_doc_say(d, text, UI_MB_ERROR);
}

// Writes path; on success it becomes the document's path.
static bool save_to(ui_doc *d, const char *path)
{
    char err[160] = "";
    errno = 0;
    if (d->save(d->user, path, err, sizeof err) != 0) {
        report(d, "save", path, err, errno);
        return false;
    }
    ui_doc_set_path(d, path);
    return true;
}

bool ui_doc_save(ui_doc *d)
{
    return d->path[0] == '\0' ? ui_doc_save_as(d) : save_to(d, d->path);
}

bool ui_doc_save_as(ui_doc *d)
{
    char path[sizeof d->path];
    snprintf(path, sizeof path, "%s", d->path[0] != '\0' ? d->path : "/sd/");
    if (ui_file_dialog_run(d->win, UI_FILE_SAVE, "Save As", d->filter, path, sizeof path) != UI_ID_OK)
        return false;
    return save_to(d, path);
}

bool ui_doc_confirm_discard(ui_doc *d)
{
    if (!d->modified)
        return true;
    char text[300];
    snprintf(text, sizeof text, "Save changes to %s?", ui_doc_name(d));
    switch (ui_message_box_run(d->win, d->app, text, UI_MB_YES_NO_CANCEL | UI_MB_QUESTION)) {
    case UI_ID_YES:
        return ui_doc_save(d);
    case UI_ID_NO:
        return true;
    default:
        return false;
    }
}

bool ui_doc_open(ui_doc *d, const char *path)
{
    char buf[sizeof d->path];
    if (path == NULL) {
        snprintf(buf, sizeof buf, "%s", d->path[0] != '\0' ? d->path : "/sd/");
        if (ui_file_dialog_run(d->win, UI_FILE_OPEN, "Open", d->filter, buf, sizeof buf) != UI_ID_OK)
            return false;
        path = buf;
    }
    char err[160] = "";
    errno = 0;
    if (d->load(d->user, path, err, sizeof err) == 0 || errno == ENOENT) {
        ui_doc_set_path(d, path);   // a missing file is a new document under that name
        return true;
    }
    int e = errno;
    report(d, "open", path, err, e);
    ui_doc_set_path(d, "");
    return false;
}
