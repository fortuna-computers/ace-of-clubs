// The Start menu (task 9.1.2): its fixed items and the programs listed in
// start.menu files, as menu items (wm_menu_item, for wm_menu_parse) plus a
// table from an item's id to its command line; and the split of a command
// line into argv. Plain C, host-tested (test/test_wm_start.c): the WM reads
// the files (/sys/etc/start.menu, then /sd/etc/start.menu) and launches.
//
// start.menu follows system.conf's rules: `Label = command line` is an
// entry; `[Name]` opens a submenu (its entries until the next `[...]`); a
// line `-` is a separator; lines starting (after spaces) with `#` or `;`
// are comments; blank lines are ignored; CR LF is fine. Entries before any
// `[...]` are at the menu's top level. A later file's top-level entries
// follow the earlier ones', and a section named as an earlier one merges
// into it.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "wm_proto.h"

#define WM_START_COMMAND_MAX 255       // bytes of a command line
#define WM_START_ARGS_MAX 16           // words of a command line

// The fixed items' ids; programs are WM_START_PROGRAM + their index.
enum {
    WM_START_ABOUT = 1,
    WM_START_KSHELL,
    WM_START_QUIT,
    WM_START_RESTART,
    WM_START_TURN_OFF,
    WM_START_PROGRAM = 16,
};

typedef struct {
    const char *name;              // for the log lines ("/sd/etc/start.menu")
    const char *text;              // NULL or len 0: a missing or empty file
    size_t len;
} wm_start_file;

typedef struct {
    int n;
    // The title (depth 0) first, then the items (depth 1, a section's
    // entries depth 2). Labels point into the menu's own copy of the text.
    wm_menu_item items[WM_MENU_ITEMS_MAX];
    int programs;
    const char *command[WM_MENU_ITEMS_MAX];   // by id - WM_START_PROGRAM
    char *text;                    // owned
} wm_start_menu;

// One log line ("/sd/etc/start.menu:4: no '=' (Label = command); line
// skipped"), without the WM's prefix.
typedef void (*wm_start_log_fn)(void *ctx, const char *line);

// Build the Start menu from n files, in order: About Ace of Clubs, a
// separator, the files' entries, a separator, kshell, Quit GUI (only when
// quit_gui), Restart..., Turn off.... Bad lines are skipped and logged;
// past WM_MENU_ITEMS_MAX items the rest of the entries are left out, with
// one log line. 0, or -ENOMEM (sm is then empty). Free with wm_start_free.
int wm_start_build(wm_start_menu *sm, const wm_start_file *files, int n, bool quit_gui,
                   wm_start_log_fn log, void *ctx);
void wm_start_free(wm_start_menu *sm);

// A program item's command line; NULL for any other id.
const char *wm_start_command(const wm_start_menu *sm, uint16_t id);

// Split line in place on spaces and tabs (no quoting) into argv (up to
// WM_START_ARGS_MAX words, then NULL). The first word must be an absolute
// path. argc, or -EINVAL (no words, a relative first word) or -E2BIG, with
// why ("not an absolute path: wmdemo").
int wm_start_split(char *line, char *argv[WM_START_ARGS_MAX + 1], char *why, size_t size);
