// ide_defs.h -- the output of /sys/lualib/tl_refs.lua (task 5.4g3): where each name of a file is
// defined. One line per reference: "L:C:LEN PATH:DL:DC" (1-based lines and columns in bytes).
#ifndef IDE_DEFS_H
#define IDE_DEFS_H
#include <stddef.h>

typedef struct {
    int line, col, len;     // the name's place, 0-based (the editor's)
    char *path;             // the definition's file as the helper printed it
    int dline, dcol;        // the definition, 0-based
} ide_def_ref;

typedef struct {
    ide_def_ref *v;
    int n, cap;
} ide_defs;

void ide_defs_init(ide_defs *d);
void ide_defs_free(ide_defs *d);
// Add one line (no newline). 0; -1 and errno EINVAL when it is malformed (nothing added), ENOMEM.
int ide_defs_add_line(ide_defs *d, const char *line);
// Add every line of text (len bytes). A malformed line is skipped with a warning on stderr.
// Returns how many lines were added, -1 and errno ENOMEM.
int ide_defs_parse(ide_defs *d, const char *text, size_t len);
// The reference whose name holds the 0-based position (first and last byte count), or NULL.
const ide_def_ref *ide_defs_find(const ide_defs *d, int line, int col);

#endif
