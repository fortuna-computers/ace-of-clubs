# ui.h

The widget library: windows made of widgets, on top of the window manager's
client library ([`wm_client.h`](wm-client.md)). It is **retained mode**: the
program builds its widgets once; the library keeps the tree, repaints what
changed and calls the program's callbacks. A shared library, `ui`
(`/sys/lib/libui.so.1`; `ACE_USES = ui`), or compiled into a program with
`$(ACE_UI)`; see the [overview](gui-overview.md). The widgets themselves are in
[Widgets](widgets.md) (index) and [Widget reference](ui-widgets.md).

Concepts:

- A **window** is the root widget of a tree. Every widget has a parent, a
  position relative to it, and is clipped to it (by the graphics card, to the
  pixel). Later children are on top of earlier ones.
- Each widget kind is a **message proc**, `int proc(w, msg, arg)`: it returns 1
  when it handled the message, else it passes it to `ui_default_proc`. Programs
  get typed functions and callbacks (`ui_on`); custom widgets are procs too.
- Drawing happens only in `UI_MSG_PAINT`, with the `ui_draw_*` helpers, in the
  widget's coordinates; colors come from the theme (`ui_color`).
- Errors: constructors return `NULL`, other calls -1, with `errno`; bad
  arguments (`NULL`, a widget being destroyed, drawing outside paint) give
  `EINVAL` and a line on standard error naming the function. Nothing aborts.
- The library is **not thread-safe**: one thread uses it.

## Example

A window with a label, a text field and a button; the button shows a message box.

```c
#include <stdio.h>
#include <ui.h>

static void greet(ui_widget *button, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    ui_widget *field = user;
    char text[300];
    snprintf(text, sizeof text, "Hello, %s!", ui_widget_text(field));
    ui_message_box_run(ui_widget_window(button), "Greeting", text,
                       UI_MB_OK | UI_MB_INFO);
}

int main(void)
{
    if (ui_init() < 0) {
        perror("ui_init");
        return 1;
    }
    ui_window *win = ui_window_new("Greeter", 240, 90, 0);
    ui_label_new(win, 10, 14, 0, 0, "Name:");
    ui_widget *name = ui_field_new(win, 60, 10, 160, 0);
    ui_widget *button = ui_button_new(win, 10, 50, 0, 0, "Greet");
    ui_on(button, UI_CLICKED, greet, name);
    ui_window_set_default(win, button);   // Enter presses it

    ui_run();
    ui_exit();
    return 0;
}
```

## The library and the loop

```c fragment
int ui_init(void);
void ui_exit(void);
int ui_run(void);
void ui_quit(void);
int ui_fd(void);
int ui_dispatch(void);
int ui_next_timeout(void);
```

- `ui_init` connects to the window manager and gets the theme. It returns 0, or
  -1 with `wm_connect`'s errors (`ENOENT` when no window manager runs).
- `ui_exit` destroys every window and widget and disconnects.
- `ui_run` dispatches events until `ui_quit` is called or no window is left. It
  returns 0, or -1 with `ECONNRESET` (the window manager is gone).
- A program with its own loop polls `ui_fd()` (`POLLIN`) with the timeout
  `ui_next_timeout()` (ms until the next timer; 0: due now; -1: none) and calls
  `ui_dispatch()`, which handles everything waiting without blocking: events,
  ready watched descriptors, due timers; then it repaints what changed.

### Timers and file descriptors

```c fragment
typedef void (*ui_fd_cb)(int fd, short revents, void *user);
int ui_watch_fd(int fd, short events, ui_fd_cb cb, void *user);
int ui_unwatch_fd(int id);

typedef void (*ui_timer_cb)(int id, void *user);
int ui_timer(int ms, bool repeat, ui_timer_cb cb, void *user);
int ui_timer_cancel(int id);
```

`ui_watch_fd` calls `cb` when `fd` has the `poll` events asked for (a pipe from a
worker thread, a socket, a pty...). `ui_timer` calls `cb` after `ms`
milliseconds, and then every `ms` if `repeat`. Both return an id, or -1.

## Windows

```c fragment
#define UI_RESIZABLE 0x01
ui_window *ui_window_new(const char *title, int w, int h, unsigned flags);
int ui_window_set_title(ui_window *win, const char *title);
int ui_window_resize(ui_window *win, int w, int h);
int ui_window_set_menu(ui_window *win, const wm_menu_item *items, size_t n);
int ui_window_id(ui_window *win);
int ui_window_set_default(ui_window *win, ui_widget *w);
int ui_window_set_cancel(ui_window *win, ui_widget *w);
ui_widget *ui_window_default(ui_window *win);
ui_widget *ui_window_focused(ui_window *win);
```

`ui_window_new` makes a window whose client part is `w` x `h`, placed by the
window manager. Without `UI_RESIZABLE` it is fixed (no resizing, no maximize).
`ui_window_resize` asks the window manager for a new client size `w` x `h`, keeping the
top-left corner; the window manager decides, and the new size counts when `UI_RESIZED`
arrives. It returns 0, or -1 and `errno` (`EINVAL`: not a window, `w` or `h` below 1
or above 32767).
`ui_window_set_menu` puts menus in the window manager's menu bar (see
[`wm_menu_set`](wm-client.md#menus)); picks come as `UI_MENU`. `ui_window_id` is
the window manager's id, for direct `wm_client.h` calls.

The **default** widget gets `UI_MSG_DEFAULT_KEY` on Enter, and the **cancel**
widget on Esc, when the focused widget did not handle the key. A button set as
either one is clicked.

## Dialogs

A dialog is a window the window manager keeps modal over its owner: the owner
gets no input while it is open (the program's other windows do), and the user's
clicks on the owner bring the dialog up.

```c fragment
enum { UI_ID_OK = 1, UI_ID_CANCEL, UI_ID_YES, UI_ID_NO };

ui_window *ui_dialog_new(ui_window *owner, const char *title, int w, int h, unsigned flags);
int ui_dialog_end(ui_window *dlg, int result);
int ui_dialog_run(ui_window *dlg);
```

- `ui_dialog_new`: a modal window over `owner` (`NULL`: centered on the screen,
  blocks nothing), placed by the window manager. Fill it with widgets like any
  window. Its close box, and Esc when no cancel widget is set, end it with
  `UI_ID_CANCEL` (a `UI_CLOSE` callback replaces the close box's).
- `ui_dialog_end`: closes it with `result` (0 or more): `UI_DIALOG_DONE` (the
  result, as an `int *`) is sent to the dialog, and it is destroyed.
- `ui_dialog_run`: runs a nested loop (timers, watched descriptors and the other
  windows go on) until the dialog ends, and returns its result, or -1 with
  `ECANCELED` (its owner was destroyed, or `ui_quit` ran), `ECONNRESET` or
  `EINVAL`. Destroying the owner (or `ui_exit`) ends its dialogs first, newest
  first.

### Message and input boxes

```c fragment
#define UI_MB_OK            0x000
#define UI_MB_OK_CANCEL     0x001
#define UI_MB_YES_NO        0x002
#define UI_MB_YES_NO_CANCEL 0x003
#define UI_MB_INFO          0x010
#define UI_MB_WARNING       0x020
#define UI_MB_ERROR         0x030
#define UI_MB_QUESTION      0x040
#define UI_MB_DEFAULT2      0x100
#define UI_MB_DEFAULT3      0x200

ui_window *ui_message_box(ui_window *owner, const char *title, const char *text,
                          unsigned flags, ui_cb cb, void *user);
int ui_message_box_run(ui_window *owner, const char *title, const char *text,
                       unsigned flags);

#define UI_IB_PASSWORD 0x01
ui_window *ui_input_box(ui_window *owner, const char *title, const char *prompt,
                        const char *initial, unsigned flags, ui_cb cb, void *user);
const char *ui_input_box_text(ui_window *box);
int ui_input_box_run(ui_window *owner, const char *title, const char *prompt,
                     const char *initial, unsigned flags, char *buf, size_t size);
```

A **message box** shows the text (`\n` breaks lines; long lines wrap at about
two thirds of the screen's width), an optional icon and the buttons OK, Cancel,
Yes and No, chosen by the flags: one button set, one icon, one default. Esc and
the close box give `UI_ID_CANCEL`, or `UI_ID_NO` with no Cancel button.
`ui_message_box` returns the box and calls `cb` (the `UI_DIALOG_DONE` callback,
may be `NULL`) when it ends; `ui_message_box_run` blocks and returns the result.

An **input box** shows a prompt and a text field holding `initial`, all
selected, with OK (the default) and Cancel. `ui_input_box_run` copies the text
into `buf` on `UI_ID_OK` (the field's limit is `size - 1` bytes).

### Font dialog

```c fragment
ui_window *ui_font_dialog(ui_window *owner, const char *title, const char *initial,
                          ui_cb cb, void *user);
const char *ui_font_dialog_font(ui_window *dlg);
int ui_font_dialog_run(ui_window *owner, const char *title, char *font, size_t size);
```

A **font dialog** works on font *names* ([ui_font.h](ui-font.md): `"0"` to `"4"` for
the built-in fonts, or the absolute path of an `.fvf` file). It lists the fonts of
`ui_font_list` (the built-in ones, then `/sys/fonts` and `/sd/fonts`) by their short
names ("Fortuna 7x14", "Terminus 10x20"), with a preview of three lines of sample text
in the selected one (loaded with `ui_font_load`; a file that does not load previews in
font 0), **Browse...**, OK (the default) and Cancel. Browse... opens the Open file
dialog filtered to `*.fvf`: the file picked joins the list and is selected. `initial` is
selected first; a name that is not in the folders (a file somewhere else) is added as
the first row. `title` `NULL` is "Font". Enter or a double-click on a row is OK; Esc and
the close box are Cancel. `ui_font_dialog` returns the dialog and calls `cb` (the
`UI_DIALOG_DONE` callback, may be `NULL`) when it ends; inside `cb`, `ui_font_dialog_font`
gives the pick, valid until `cb` returns. It returns `NULL` and `EINVAL` for anything that is
not a live font dialog, and `ui_font_dialog` fails with `EINVAL` when `initial` is `NULL` or
neither `"0"`-`"4"` nor an absolute path. `ui_font_dialog_run` blocks: `font` (a buffer of
`size` bytes) is the initial pick, written with the new name on `UI_ID_OK` and left alone
otherwise; it returns the result, or -1 and `EINVAL` for a `NULL` or not NUL-ended `font`
or a bad name, `ENAMETOOLONG` when the pick does not fit. The names it stores are what the
programs keep in their configuration; turn one into a slot for `ui_widget_set_font` with
`ui_font_load`.

### Find and Replace dialog

```c fragment
#define UI_FIND_CASE 0x01   // match case (else ASCII letters fold)
#define UI_FIND_WORD 0x02   // whole words only
#define UI_FIND_UP   0x04   // search backward
#define UI_FIND_WRAP 0x08   // go on from the other end
#define UI_FIND_TEXT_MAX 128   // bytes, NUL included, of what and with
typedef enum { UI_FIND_NEXT, UI_FIND_REPLACE_ONE, UI_FIND_REPLACE_ALL } ui_find_action;
typedef struct {
    ui_find_action action;
    unsigned flags;
    char what[UI_FIND_TEXT_MAX];   // never "" in a UI_FIND event
    char with[UI_FIND_TEXT_MAX];   // "" in find mode
} ui_find_req;

ui_window *ui_find_dialog(ui_window *owner, bool replace, const ui_find_req *init,
                          ui_cb cb, void *user);
int ui_find_dialog_run(ui_window *owner, bool replace, ui_find_req *req,
                       ui_cb cb, void *user);
```

A **find dialog** asks the user what to look for and hands the program
requests; it searches nothing itself. It has a "Find what:" field (and
"Replace with:" in replace mode), the check boxes Match case, Whole word and
Wrap around, a Direction group (Up or Down) in find mode only (replace
searches down), and buttons on the right. `init` (may be `NULL`) fills the
fields and options (`with` and `UI_FIND_UP` are ignored in the other mode).

`cb` (may be `NULL`) gets `UI_FIND` (arg `ui_find_req *`, valid during the
call) for each button press, and `UI_DIALOG_DONE`. In find mode, Find Next
(the default) emits `UI_FIND` and ends the dialog with `UI_ID_OK`. In replace
mode, Find Next, Replace and Replace All emit and the dialog stays open;
Cancel, Esc and the close box end it with `UI_ID_CANCEL`. The three buttons
(and Enter) do nothing while "Find what" is empty, and each field takes at most
`UI_FIND_TEXT_MAX - 1` bytes. The callback may change the owner's text, or
open a message box over the dialog (`ui_message_box_run(dlg, ...)`).

`ui_find_dialog` returns the dialog, or `NULL` with `EINVAL` (owner not a
window, texts not NUL-ended or not UTF-8, unknown flags). `ui_find_dialog_run`
blocks: `req` is the initial state, and on return holds the last request sent
(left alone if none was), so F3 can repeat it. It returns the result, or -1
and `EINVAL` for a `NULL` `req`.

### File dialog

```c fragment
typedef enum { UI_FILE_OPEN, UI_FILE_SAVE, UI_FILE_FOLDER } ui_file_mode;
ui_window *ui_file_dialog(ui_window *owner, ui_file_mode mode, const char *title,
                          const char *path, const char *filter, ui_cb cb, void *user);
const char *ui_file_dialog_path(ui_window *dlg);
int ui_file_dialog_run(ui_window *owner, ui_file_mode mode, const char *title,
                       const char *filter, char *path, size_t size);
```

A **file dialog** picks a file to open or save (about 400x310 pixels, not
resizable). It shows the folder (cut on the left with `...` when long) and an
**Up** button, a list (a `../` row first, which goes up like **Up**, except at
`/`; then folders, as `name/`, then files; each group sorted
without regard to case; dotfiles included), a **File name:** field, a **Files of
type:** drop-down (only when there is a filter) and **Open** or **Save** (the
default) and **Cancel**. `/` lists the volumes (`sys`, `sd`...), not `mq`.

`title` `NULL` is "Open" or "Save As". `path` (may be `NULL` or empty) is where to
start: a folder, or a file (its folder is shown and its name is in the field).
Without it the dialog starts in the folder the last file dialog of the process
ended in, else in the current folder; a folder that can't be read falls back to
the current folder, then `/`.

`filter` (may be `NULL`: all files) is `"label|pat;pat|label|pat"`: pairs of a
label and `;`-separated patterns, matched on the file name with `fnmatch`, e.g.
`"Markdown|*.md;*.markdown|All files|*"`. The first pair is the initial type;
folders are always listed. A malformed filter (an empty label or pattern list, an
odd number of fields) fails with `EINVAL`.

Keys and clicks: Enter or a double-click on a folder enters it, on a file picks
it; Backspace goes up (while the field has the focus it edits the text, as
usual). A name typed in the field is relative to the folder shown, or absolute
(`.` and `..` are resolved): a folder is entered, a name with `*` or `?`
filters the list, anything else is the file. Open needs the file to exist;
Save refuses `/` and `/sys` (and below) as read-only (the check is by path, so a
write-protected SD card isn't seen), needs the folder to exist, and asks
"Replace it?" for an existing file. Each refusal is an error box and the
dialog stays. No extension is added on Save. Paths are at most 255 bytes.

`UI_FILE_FOLDER` picks a **folder**: the list shows folders only, the field is
**Folder:**, the default button is **Select**, there is no type drop-down (a
`filter` fails with `EINVAL`) and `title` `NULL` is "Select Folder". Enter or a
double-click on a row only enters that folder; **Select** (or Enter in the
field) returns the folder typed in the field (relative or absolute; a missing
folder or a file is the error box "Folder not found: path"), else the selected
row's folder, else the folder shown. `/` can be returned, and read-only folders
aren't refused: the program gets the error when it writes. A `path` that is a
file starts in its folder with the field empty.

`ui_file_dialog` returns the dialog and calls `cb` (the `UI_DIALOG_DONE`
callback, may be `NULL`) when it ends; inside `cb`, after `UI_ID_OK`,
`ui_file_dialog_path` gives the absolute, normalized path (it is `NULL` for any
other result, and `EINVAL` is set for anything that is not a live file dialog).
`ui_file_dialog_run` blocks: `path` is the start, and on `UI_ID_OK` is replaced
by the picked path (left alone otherwise). It returns the result, or -1 with
`EINVAL` (`path` `NULL` or not terminated within `size`, `size` 0, bad mode or
filter) or `ENAMETOOLONG` (the picked path doesn't fit in `size`).

### Organize Bookmarks dialog

```c fragment
#include <ui_bookmarks.h>
int ui_bookmarks_run(ui_window *owner, const char *title, bm_list *list, const char *path);
```

A modal dialog over `owner` that edits a bookmark list ([`<bookmarks.h>`](../util.md)). It is
compiled apart from the other widgets: build with `$(ACE_UI_BM)` (make) or `${ACE_UI_BM}`
(CMake), which bring the list and the widget library, so a program without bookmarks does not
link it. `title` is the window's title (`NULL`: "Organize Bookmarks").

The dialog shows the bookmarks' titles in a list (the URL for a bookmark with an empty
title) and the buttons Open, Edit..., Move Up, Move Down, Delete and Close. Under the list
two lines show the selected row's URL (without its password, cut with `...`) and its
description (wrapped to two lines, cut with `...`); they are empty without a selection. The
buttons are dim without a selection, Move Up on the first row and Move Down on the last.
Edit... opens the Edit Bookmark box: the URL, a Name field (80 bytes at most) and a
Description field (160 bytes); OK saves both. Delete asks `Delete "TITLE"?`.
After a move the moved row stays selected.

The dialog changes `list` in place and saves it to `path` after each change. If a save
fails, an error box names `path` and the error, and the change stays in memory. The call
does not report whether anything changed, so the owner rebuilds its menu after it, whatever
the result.

It returns the index picked with Open (or a double click or Enter on a row), -1 on Close or
Esc, and -1 with `errno` when the dialog could not be built (`ECANCELED` if the loop ended
while it was open).

### File documents

`<ui_doc.h>` is what a one-window editor needs to keep a file: the path, the modified
flag, the window title and the Save, Save As, Open and "Save changes?" steps over the
message box and the file dialog above. The app owns the content and reads and writes it
in two callbacks; `ui_doc.c` is part of the widget library (`ACE_UI`).

```c
typedef int (*ui_doc_io)(void *user, const char *path, char *err, size_t errlen);

typedef struct {
    ui_window *win;       // the dialogs' parent; its title is kept as "[*]NAME - APP"
    const char *app;      // "Notepad": title suffix and message box caption
    const char *filter;   // the file dialog's filter, as ui_file_dialog_run takes it
    ui_doc_io load, save;
    void *user;
    char path[256];       // "" = Untitled
    bool modified;
    ...
} ui_doc;

void ui_doc_init(ui_doc *d, ui_window *win, const char *app, const char *filter,
                 ui_doc_io load, ui_doc_io save, void *user);
const char *ui_doc_name(const ui_doc *d);
void ui_doc_set_path(ui_doc *d, const char *path);
void ui_doc_set_modified(ui_doc *d, bool modified);
bool ui_doc_confirm_discard(ui_doc *d);
bool ui_doc_save(ui_doc *d);
bool ui_doc_save_as(ui_doc *d);
bool ui_doc_open(ui_doc *d, const char *path);
void ui_doc_say(ui_doc *d, const char *text, unsigned flags);
```

- A callback returns 0, or -1 with `errno` set and, in `err`, a message for the user (it
  may stay empty: `strerror(errno)` is used). A `load` installs the content in the app;
  when it fails it leaves the app with an empty document.
- `ui_doc_init` clears the struct and keeps the arguments; the window may have any title
  until the first change.
- `ui_doc_name` is the base name of the path, or `"Untitled"`.
- `ui_doc_set_path` is for the app after it installed new content (New: `""`): it sets the
  path, clears `modified` and updates the title. `ui_doc_set_modified` sets the flag (the
  app calls it with `true` when the content changes) and updates the title, which is
  `"[*]NAME - APP"` (the `*` while modified), only when its text changes.
- `ui_doc_confirm_discard` is true when the content may be dropped: unmodified, or the
  user chose Yes and the save worked, or chose No. Cancel, or a failed save, give false.
- `ui_doc_save` writes the path (Save As when it is `""`); `ui_doc_save_as` asks with the
  Save dialog, seeded with the path or `/sd/`. They return false when the write failed (a
  box "Can't save PATH: ERR") or the dialog was cancelled; the path and `modified` then
  stay as they were. On success the file becomes the document's path and `modified` is
  cleared.
- `ui_doc_open(d, path)` loads path, or with `NULL` asks with the Open dialog (seeded the
  same way). It does not ask about unsaved changes: call `ui_doc_confirm_discard` first. A
  missing file (`load` failed with `ENOENT`) is a new document under that name: true. Any
  other error shows "Can't open PATH: ERR", leaves the document Untitled and unmodified,
  and returns false, as a cancelled dialog does (nothing changes then).
- `ui_doc_say` shows a message box captioned with `app` (flags as `ui_message_box_run`'s,
  `UI_MB_OK` added).

## Widgets and their functions

```c fragment
typedef int (*ui_proc)(ui_widget *w, int msg, void *arg);

ui_widget *ui_widget_new(ui_widget *parent, ui_proc proc, int x, int y, int w, int h,
                         size_t data_size);
void *ui_widget_data(ui_widget *w);
int ui_widget_destroy(ui_widget *w);
int ui_widget_move(ui_widget *w, int x, int y, int width, int height);
void ui_widget_rect(ui_widget *w, int *x, int *y, int *width, int *height);
ui_widget *ui_widget_parent(ui_widget *w);
ui_window *ui_widget_window(ui_widget *w);
int ui_widget_enable(ui_widget *w, bool on);
int ui_widget_show(ui_widget *w, bool on);
bool ui_widget_enabled(ui_widget *w);
bool ui_widget_visible(ui_widget *w);
int ui_widget_set_flags(ui_widget *w, unsigned flags);   // UI_FOCUSABLE
int ui_widget_set_tab_index(ui_widget *w, int n);
int ui_widget_focus(ui_widget *w);
bool ui_widget_has_focus(ui_widget *w);
int ui_widget_set_font(ui_widget *w, int slot);
int ui_widget_set_text(ui_widget *w, const char *utf8);
const char *ui_widget_text(ui_widget *w);
void ui_widget_invalidate(ui_widget *w);
void ui_widget_invalidate_rect(ui_widget *w, int x, int y, int width, int height);
int ui_widget_capture(ui_widget *w);
void ui_widget_set_user(ui_widget *w, void *user);
void *ui_widget_user(ui_widget *w);
```

- `ui_widget_new` makes a widget in `parent` at `x`, `y` (the parent's
  coordinates), with a private zeroed block of `data_size` bytes for its proc
  (`ui_widget_data`). The proc gets `UI_MSG_CREATE`. All the built-in
  constructors are built on it ([Widget reference](ui-widgets.md)).
- `ui_widget_destroy` destroys the widget and its children (`UI_MSG_DESTROY` to
  each, children first). It is **deferred** until the current dispatch returns,
  so callbacks never see a freed widget; calls on it meanwhile give `EINVAL`. On
  a window it closes the window.
- `ui_widget_move` moves and resizes (a window cannot). The size becomes
  explicit: the widget is no longer auto-sized. A width or height of 0 in a
  constructor means "fit the text".
- Disabled widgets (themselves or through a parent) get no input and draw
  greyed. Hidden ones are not drawn.
- **Focus and Tab.** A widget with `UI_FOCUSABLE` takes the keyboard focus (Tab or
  a click). The Tab order is creation order unless `ui_widget_set_tab_index`
  says otherwise (lower first).
- `ui_widget_set_font` selects a built-in font, 0 to 4 (default 0, 7x14), or the slot of a font
  file that `ui_font_load` gave ([ui_font.h](ui-font.md)); any other slot fails with `EINVAL`.
- `ui_widget_set_text` sets the widget's text (a caption or the contents), UTF-8,
  copied; it recomputes auto-sized dimensions and never calls the program's
  callbacks. Setting a label's text to the text it already has does nothing (no repaint). `ui_widget_text` is never `NULL` and is valid until the text changes.
- `ui_widget_invalidate` repaints the widget (and what lies on it) at the end of
  this dispatch. `ui_widget_invalidate_rect` repaints only a rectangle of it: the
  widget's paint still runs whole, but the card clips it, so only that area
  changes on the screen. The text field, text area and code editor use it for the
  blinking caret, and the text area and scroll bar for what a key or a drag
  changed, so they do not flicker. A scrolled view (the text area, the Markdown
  view and so on) moves the pixels already shown with the card's scroll command
  and paints only the strip scrolled in; a jump of a whole view or more repaints
  it.
- `ui_widget_capture` sends the mouse to the widget until every button is up (a
  press does this itself).

## Callbacks

```c fragment
typedef void (*ui_cb)(ui_widget *w, int event, void *arg, void *user);
int ui_on(ui_widget *w, int event, ui_cb cb, void *user);
int ui_emit(ui_widget *w, int event, void *arg);
```

`ui_on` sets (or, with `cb` `NULL`, removes) the callback of a (widget, event)
pair. `ui_emit` is for widget procs: it calls the program's callback, if any.

| Event | On | Meaning (`arg`) |
|---|---|---|
| `UI_CLOSE` | window | the close box; with no callback the window is destroyed |
| `UI_RESIZED` | window | a new client size (`ui_size *`) |
| `UI_MENU` | window | a menu item was picked (`int *`, the item's id) |
| `UI_FOCUS` | window | got or lost the keyboard (`bool *`) |
| `UI_LOST` | window | the card's images and fonts are gone (kshell): upload yours again |
| `UI_MENU_CLOSED` | any | its popup menu closed |
| `UI_CONTEXT` | any | its context menu is asked for (`ui_context *`) |
| `UI_DIALOG_DONE` | dialog | it ended (`int *`, the result; -1 when aborted) |
| `UI_FIND` | find dialog | a button asked for a search (`ui_find_req *`) |
| `UI_CLICKED` | button | pressed and released over it |
| `UI_CHANGED` | widgets | state or contents changed **by the user** |
| `UI_LIST_HEADER` | list with columns | a header cell was clicked (`(void *)(intptr_t)` column index); the program sorts and calls `ui_list_set_sort` |
| `UI_ACTIVATE` | field, area, list, tree | Enter (Ctrl+Enter in an area); a double-click on a list or tree row |
| `UI_EXPAND` | tree | a node with no children yet is opening: add them now (`ui_tree_node *`) |
| `UI_COLLAPSE` | tree | the user closed a node; its children may be removed (`ui_tree_node *`) |

The calls a program makes never emit `UI_CHANGED`; a tree's `ui_tree_expand` and
`ui_tree_show` emit `UI_EXPAND` for a node they open that has no children yet. The terminal widget's events
are in [ui_term.h](ui-term.md); the document view's `UI_LINK`, `UI_IMAGE`, `UI_FORM`, `UI_LOADED` and `UI_IMAGE_DONE` are in
[ui_view.h](ui-view.md).

## Custom widgets

A widget kind is a proc. This one counts clicks:

```c fragment
typedef struct { int clicks; } counter;

static int counter_proc(ui_widget *w, int msg, void *arg)
{
    counter *c = ui_widget_data(w);
    switch (msg) {
    case UI_MSG_PAINT: {
        char s[16]; int x, y, cw, ch;
        ui_widget_rect(w, &x, &y, &cw, &ch);
        snprintf(s, sizeof s, "%d", c->clicks);
        ui_draw_bevel(w, 0, 0, cw, ch, false);
        ui_draw_text(w, 4, 4, s, ui_color(UI_COLOR_TEXT), -1);
        return 1; }
    case UI_MSG_MOUSE_UP:
        if (((ui_mouse *)arg)->inside) { c->clicks++; ui_widget_invalidate(w); }
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

// ui_widget_new(win, counter_proc, 10, 10, 60, 24, sizeof(counter));
```

The messages a proc gets:

| Message | `arg` | Meaning |
|---|---|---|
| `UI_MSG_CREATE`, `UI_MSG_DESTROY` | | the widget was made, or is about to be freed |
| `UI_MSG_PAINT` | `ui_paint *` | draw the area given (the widget's coordinates) |
| `UI_MSG_MOUSE_DOWN`, `_UP`, `_MOVE` | `ui_mouse *` | mouse; `_UP`'s `inside` says whether it was released over the widget |
| `UI_MSG_WHEEL` | `ui_mouse *` | the wheel; bubbles to the parents until handled |
| `UI_MSG_ENTER`, `UI_MSG_LEAVE` | | the pointer came over or left |
| `UI_MSG_KEY_DOWN`, `_UP` | `ui_key *` | keys; unhandled ones bubble to the parents, then the window |
| `UI_MSG_CHAR` | `ui_key *` | after a key press nobody handled, when it has a character |
| `UI_MSG_FOCUS_IN`, `UI_MSG_FOCUS_OUT` | | keyboard focus |
| `UI_MSG_RESIZE` | `ui_size *` | the new size |
| `UI_MSG_ENABLE` | `bool *` | enabled or disabled (itself and through its parents) |
| `UI_MSG_THEME` | | the colors changed |
| `UI_MSG_DEFAULT_KEY` | `ui_key *` | Enter or Esc for the window's default or cancel widget |
| `UI_MSG_SET_TEXT`, `UI_MSG_FIT` | | the text changed; how big the text wants the widget |
| `UI_MSG_TAB_STOP` | | may Tab land here? 1 (default) or 0 |
| `UI_MSG_CONTEXT` | `ui_context *` | a context menu was asked for; bubbles |
| `UI_MSG_EDIT` | `ui_edit_cmd *` | cut, copy, paste, select all, undo or redo |
| `UI_MSG_MENU` | `int *` | an item of a popup menu this widget opened was picked |
| `UI_MSG_CAN_EDIT` | `ui_edit_cmd *` | return 1 if the command applies now, else 0 (`ui_widget_can_edit`) |

`ui_mouse` has `x`, `y`, `button`, `buttons`, `mods`, `inside`, `double_click`
and `wheel`; `ui_key` has `hid` (the USB HID code), `mods`, `ch` (the Unicode
character, 0: none) and `utf8`. The modifier bits are `UI_MOD_SHIFT`,
`UI_MOD_CTRL`, `UI_MOD_ALT` and `UI_MOD_SUPER`; the buttons `UI_BUTTON_LEFT`,
`_RIGHT` and `_MIDDLE`.

### Drawing (during `UI_MSG_PAINT` only)

```c fragment
int ui_draw_rect(ui_widget *w, int x, int y, int width, int height, int color, bool fill);
int ui_draw_line(ui_widget *w, int x1, int y1, int x2, int y2, int color);
int ui_draw_circle(ui_widget *w, int cx, int cy, int r, int color, bool fill);
int ui_draw_text(ui_widget *w, int x, int y, const char *utf8, int fg, int bg);
int ui_draw_bevel(ui_widget *w, int x, int y, int width, int height, bool sunken);
int ui_draw_focus(ui_widget *w, int x, int y, int width, int height);
int ui_draw_clip(ui_widget *w, int x, int y, int width, int height);
int ui_draw_image(ui_widget *w, int x, int y, int slot);
int ui_text_width(ui_widget *w, const char *utf8);
int ui_font_height(ui_widget *w);
```

Coordinates are the widget's; colors are palette indices 0 to 15. `ui_draw_text`
draws one line of UTF-8 in the widget's font (`bg` of -1 is transparent).
`ui_draw_clip` narrows drawing to a rectangle until the next call or the end of
the paint. `ui_draw_bevel` and `ui_draw_focus` are one card command each (protocol 8), however
big the rectangle (sides up to 65535 pixels, else `EINVAL`). `ui_draw_image` draws a card image slot you allocated and uploaded
(`wm_image_alloc`, `wm_upload`).

## Drag and drop

Inside one window, from a list box to a list box (or itself) or to a tree view. The library tracks
the gesture and the target; what is dragged stays with the program, which knows
its own selection.

```c fragment
typedef enum { UI_DROP_NONE, UI_DROP_COPY, UI_DROP_MOVE } ui_drop_effect;
typedef struct {
    ui_widget *source;      // the widget the drag started on
    int x, y;               // the pointer, in the receiving widget's coordinates
    unsigned mods;          // UI_MOD_* held now
    bool accept;            // UI_DRAG_BEGIN: set by the source's callback
    ui_drop_effect effect;  // UI_DRAG_OVER: set by the target's callback; UI_DROP and UI_DRAG_END: the result
} ui_drag;
```

The flow, with the events as `ui_on` callbacks (argument `ui_drag *`):

1. The user presses on an already selected row of a list box (no Ctrl or
   Shift) and moves 4 px or more. If the list has a `UI_DRAG_BEGIN` callback it
   runs on the source; it sets `d->accept = true` to start the drag. Without
   the callback, or without `accept`, nothing changes: the drag selects rows as
   usual.
2. On every move the widget under the pointer (or the nearest parent with the
   callback) gets `UI_DRAG_OVER` and sets `d->effect`; it comes in as
   `UI_DROP_NONE`. The source gets it too when the pointer is over it, and may
   refuse. A widget the pointer left gets no message: clear its drop row
   (`ui_list_set_drop_row(w, -1)`) when the next `UI_DRAG_OVER` goes to another
   widget, and on `UI_DRAG_END`.
3. Releasing the button sends one last `UI_DRAG_OVER`; if the target answered
   COPY or MOVE it gets `UI_DROP` (`d->effect` is the answer), then the source
   gets `UI_DRAG_END` with the same effect (`UI_DROP_NONE` when nothing was
   dropped). Esc cancels the drag: `UI_DRAG_END` with NONE, no drop, and the
   rest of the gesture is ignored.
4. A target destroyed during the drag means no drop; a source destroyed gets no
   `UI_DRAG_END`. A source hidden or disabled during the drag ends it: it gets
   `UI_DRAG_END` with NONE, and the rest of the gesture is ignored.

Near a list's or tree's top or bottom edge (within one row) it scrolls one row
per 100 ms, and `UI_DRAG_OVER` is sent again after each step. A tree is a
target only (`ui_tree_node_at`, `ui_tree_set_drop_node`; clear its drop node
like a list's drop row); a closed node that can open opens after 1 s under the
pointer. `uitest drag` opens
two lists to try it by hand.

## Theme

```c fragment
int ui_color(int role);
```

The color (a palette index 0 to 15) of a role: `UI_COLOR_FACE`, `_TEXT`,
`_TEXT_DISABLED`, `_EDGE`, `_BEVEL_LIGHT`, `_BEVEL_DARK`, `_FIELD`, `_FIELD_TEXT`,
`_HIGHLIGHT`, `_HIGHLIGHT_TEXT` and `_FOCUS`. -1 with `EINVAL` for an unknown
role. The colors come from the `wm.*` and `ui.*` settings
([Configuration](../../user/configuration.md)); a widget gets `UI_MSG_THEME`
when they change.

## Context menus

```c fragment
int ui_popup_menu(ui_widget *w, int x, int y, const wm_menu_item *items, size_t n);
```

A right press sends `UI_MSG_MOUSE_DOWN` and then `UI_MSG_CONTEXT` to the widget
under the pointer; Shift+F10 or the Menu key send it to the focused widget (or
the window). Unhandled, it bubbles to the parents and the window; the first
with a `UI_CONTEXT` callback gets it, typically to call `ui_popup_menu`. The
menu is drawn and run by the window manager, with its top-left at `x`, `y` in
`w`'s coordinates (items as in [`wm_menu_popup`](wm-client.md#menus)). `w` then
gets `UI_MENU` (the item's id) when one is picked, and `UI_MENU_CLOSED` always.

## Clipboard

```c fragment
int ui_clip_set_text(const char *utf8, size_t n);
char *ui_clip_text(void);
typedef enum { UI_EDIT_CUT, UI_EDIT_COPY, UI_EDIT_PASTE, UI_EDIT_SELECT_ALL,
               UI_EDIT_UNDO, UI_EDIT_REDO } ui_edit_cmd;
int ui_widget_edit(ui_widget *w, ui_edit_cmd cmd);
int ui_widget_can_edit(ui_widget *w, ui_edit_cmd cmd);
```

The window manager's clipboard, as text: `ui_clip_set_text` sets it (`n` 0 empties
it; `EFBIG` over 64 KB, `EILSEQ` for text that is not UTF-8) and `ui_clip_text`
returns a `malloc`'d copy (`""` when empty or not text). The text field and
the text area support cut (Ctrl+X, Shift+Del), copy (Ctrl+C, Ctrl+Ins), paste
(Ctrl+V, Shift+Ins) and select all (Ctrl+A), and a right-click menu with them.
`ui_widget_edit` sends one of them to a widget (for a program's Edit menu, with
`ui_window_focused`): 1 done, 0 not applicable (no selection, read-only,
password, nothing to undo), -1 with `errno`. `ui_widget_can_edit` asks whether
a command would do something now (for greying the menu): 1 yes, 0 no (also for
a widget that does not edit), -1 with `errno` (`EINVAL`: a bad widget or
command). For paste it says 1 when the widget takes text; it does not look at
the clipboard.

### Undo

The text field and the text area keep an undo history: Ctrl+Z or Alt+Backspace
undo, Ctrl+Y redoes (`UI_EDIT_UNDO`, `UI_EDIT_REDO`, and an Undo item at the top
of the built-in menu). Undo and redo change the text like a user edit, so
`UI_CHANGED` follows. A run of typing is one step (a blank typed after a
non-blank starts the next one, so "hello world" takes two undos); a run of
Backspace or Delete in one place is one step; a paste, a cut, typing over a
selection, and `ui_area_replace` are steps of their own. Moving the cursor,
clicking, undo and redo end a run. Undo puts back the text and the selection as
they were before the step; redo puts the cursor after the redone text. A new
edit drops what could be redone. `ui_widget_set_text`, `ui_area_append` and a
cut made by a lower length limit clear the history. It holds up to 32 KB of
stored text (the removed and inserted text of all steps; the oldest steps go
first, the newest is kept even if bigger). A password field keeps none. A
read-only area does not undo.
