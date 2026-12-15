// ui_doc.h: the file document of a one-window editor (16.26c): its path and modified
// flag, the window title, Save, Save As, Open and "Save changes?". The app owns the
// content and reads and writes it in two callbacks. Used by notepad and hexedit.
#pragma once

#include "ui.h"

// Reads or writes the document at path: 0, or -1 with errno set and a message for the user
// in err (it may stay empty: strerror(errno) is used then). A load installs the content in
// the app; when it fails it leaves the app with an empty document.
typedef int (*ui_doc_io)(void *user, const char *path, char *err, size_t errlen);

typedef struct {
    ui_window *win;            // the dialogs' parent; its title is kept as "[*]NAME - APP"
    const char *app;           // "Notepad": title suffix and message box caption
    const char *filter;        // the file dialog's filter, as ui_file_dialog_run takes it
    ui_doc_io load, save;
    void *user;
    char path[256];            // "" = Untitled
    bool modified;
    char title[300];           // the title last set (private)
} ui_doc;

void ui_doc_init(ui_doc *d, ui_window *win, const char *app, const char *filter,
                 ui_doc_io load, ui_doc_io save, void *user);

// The base name of the path, or "Untitled".
const char *ui_doc_name(const ui_doc *d);

// After the app installed new content: sets the path ("" = Untitled), clears modified and
// updates the title.
void ui_doc_set_path(ui_doc *d, const char *path);

// Sets the flag; the title changes (the "*" prefix) only when it does.
void ui_doc_set_modified(ui_doc *d, bool modified);

// true: go on, the content may be dropped (unmodified, saved, or the user said No). false:
// the user cancelled, or Save failed.
bool ui_doc_confirm_discard(ui_doc *d);

// Writes the document; Save As when it has no path. false when the write failed or the
// dialog was cancelled: path and modified stay as they were.
bool ui_doc_save(ui_doc *d);
bool ui_doc_save_as(ui_doc *d);

// Loads path (NULL: ask with the Open dialog, seeded with the path or "/sd/"). It does not
// ask about unsaved changes: call ui_doc_confirm_discard first. A missing file (ENOENT
// from load) is a new document under that name: true. Another error shows "Can't open
// PATH: ERR", leaves the document Untitled and unmodified: false. A cancelled dialog: false,
// nothing changes.
bool ui_doc_open(ui_doc *d, const char *path);

// A message box with the app's caption (flags as ui_message_box_run: UI_MB_ERROR...).
void ui_doc_say(ui_doc *d, const char *text, unsigned flags);
