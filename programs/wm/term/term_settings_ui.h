// The Terminal Settings dialog (task 9.3c3).
#pragma once

#include "term_settings.h"
#include "ui.h"

// Edit *cfg in a modal dialog over owner. UI_ID_OK: *cfg holds the new
// (validated) settings; UI_ID_CANCEL: *cfg is untouched; -1 and errno on
// failure (logged).
int term_settings_run(ui_window *owner, ts_config *cfg);
