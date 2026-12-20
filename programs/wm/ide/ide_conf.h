// ide_conf.h -- the IDE's settings, the [ide] section of system.conf (task 9.5e5).
// Pure: they are read and written through callbacks (the program passes ace_config_*),
// so the host tests need no config file. recent1..8 are ide_recent's.
#ifndef IDE_CONF_H
#define IDE_CONF_H
#include <stdbool.h>
#include <stddef.h>

#include "ide_util.h"      // IDE_PATH_MAX
#include "ide_recent.h"    // ide_recent_ops: get / set (value NULL: unset)

#define IDE_CONF_CLASSES 12   // ui_code_class values NORMAL..TYPE (UI_CODE_CLASS_COUNT)

typedef enum { IDE_MD_ASK, IDE_MD_EDITOR, IDE_MD_VIEWER } ide_md_open;

typedef struct {
    // Editor
    char font[IDE_PATH_MAX];        // a font name (ui_font.h): "0".."4" or the path of an .fvf file
    int tab_width;                  // 1-16
    bool tab_spaces, vi, auto_indent, line_numbers, brackets, folding;
    // Colors: palette 0-15 per syntax class, -1 = the editor's default
    int color[IDE_CONF_CLASSES];
    // Layout
    bool tree_right;                // read at start only
    bool toolbar, statusbar;
    int output_height;              // px, 48-1024
    int tree_width;                 // px, 80-1024
    int width, height;              // the window's size
    // Run
    bool save_before_run, clear_output;
    char lua[IDE_PATH_MAX];         // the interpreter
    // Files
    ide_md_open md_open;
    bool reopen;
} ide_conf;

extern const char *const ide_conf_class_name[IDE_CONF_CLASSES];   // "normal", "keyword", ...

void ide_conf_defaults(ide_conf *c);
// Defaults, then every key found. A bad value is reported on stderr (naming the key and
// the value) and its default is kept.
void ide_conf_load(ide_conf *c, const ide_recent_ops *ops);
// Writes the keys that differ between old and next (a color back to -1 is unset).
// 0, or -1 with *failed = the key whose write failed (the ones before it were written).
int ide_conf_save(const ide_conf *next, const ide_conf *old, const ide_recent_ops *ops, const char **failed);
// The color a class has when none is set, for putting a class back to its default.
int ide_conf_default_color(int cls);

#endif
