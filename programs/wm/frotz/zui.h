// zui: the window side of the frotz program (14.28d): the window, the screen widget, the menus,
// dialogs, and the loop the OS layer (zos_*.c) pumps. Plain C types only: the Frotz headers
// (zos_*.c) and ui.h cannot be included together (both define bool), so this is the wall
// between them.
#ifndef ZUI_H
#define ZUI_H

#include <stddef.h>

#include "zscreen_text.h"

// ---- Window and loop ---------------------------------------------------------------------------

// Connects to the window manager and opens the window (title, font 0-4 or -1 for [frotz] font).
// 0, or -1 with errno set and a message on stderr.
int zui_open(const char *title);
// Disconnects (exit does it too, but a message box must come before).
void zui_close(void);
void zui_set_title(const char *title);

// The Z-machine screen in cells.
void zui_size(int *rows, int *cols);
// Called (from zui_wait or zui_dispatch) when rows or columns changed.
void zui_on_resize(void (*cb)(void));

// Handles what is waiting, without blocking.
void zui_dispatch(void);
// Waits up to ms (-1: for ever) for an event or the next timer and handles them. Exits the
// program when the window manager goes away.
void zui_wait(int ms);
// A queued key, as a ZM_* code or a character; 0 when none.
int zui_pop_key(void);
// While a line is being read, the File menu's Save, Restore and Restart type their command.
void zui_set_line_pending(int on);
// The game is over: closing the window just ends the program.
void zui_set_ended(void);

// ---- Drawing -------------------------------------------------------------------------------------

void zui_lower_print(const char *utf8, size_t n, zs_pen pen);
void zui_lower_clear(zs_pen pen);
void zui_upper_rows(int rows);
void zui_upper_put(int row, int col, const char *utf8, zs_pen pen);
void zui_upper_clear(zs_pen pen);
void zui_input(const char *utf8, int caret);   // NULL: no input line
void zui_beep(void);

// ---- Dialogs -------------------------------------------------------------------------------------

// A box with an OK button, an error icon when `error`. Blocks.
void zui_message(const char *text, int error);
// The file dialog starting at path (in, and the answer out). 1 for OK, 0 for Cancel.
int zui_file_dialog(int save, const char *title, const char *filter, char *path, size_t size);
// The story to play when the program was started without one: the open dialog; 1 or 0.
int zui_pick_story(char *path, size_t size);
// The picker: the stories of dir (zcode.txt titles) as a list in the window; Enter or a
// double-click chooses one (path = dir/FILE, returns 1), Esc or an empty or unreadable folder
// returns 0 (the reason is shown and logged).
int zui_pick_list(const char *dir, char *path, size_t size);

#endif
