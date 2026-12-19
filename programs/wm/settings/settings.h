// The Settings app's page interface (task 9.4f). settings.c holds the window,
// the category list and the Apply / Revert / Restore defaults buttons; each
// page is a settings_page in the table there and builds the widgets of its
// right-hand side. Pages edit their model (settings_model.h); the app
// writes the config and tells the page.
#pragma once

#include <stdbool.h>

#include "settings_model.h"
#include "ui.h"

typedef struct {
    const char *name;                  // in the category list
    sm_model *model;                   // its keys (Apply, Revert, Restore defaults)
    bool (*build)(ui_widget *box, int w, int h);   // create the widgets; false: failed
    void (*load)(void);                // widgets from the model (at start, after Revert, Restore)
    const char *(*check)(void);        // NULL, or why the edits can't be applied (before Apply)
    void (*applied)(void);             // after a successful Apply or Restore: effects (reload...)
    void (*shown)(void);               // the page became visible (NULL: nothing)
    void (*hidden)(void);              // the page was hidden (NULL: nothing)
} settings_page;

extern settings_page page_background, page_appearance, page_datetime, page_system, page_processes, page_memory,
    page_services, page_ramdisk, page_screensaver;

// Called by a page after it changed the model by a user's edit.
void settings_edited(void);
// A message box on the window.
void settings_say(const char *text, unsigned icon);   // icon: UI_MB_INFO, ...
ui_window *settings_window(void);
// The config calls, for the models.
extern const sm_ops settings_config_ops;
// Ask the WM to reload the theme (every window repaints, ui apps get THEME_CHANGED).
void settings_theme_reload(void);
