// ide_project.h -- the IDE's .project file (key = value lines), pure C, host-tested.
#ifndef IDE_PROJECT_H
#define IDE_PROJECT_H
#include <stddef.h>

#define IDE_PATH_MAX 256          // bytes, NUL included, as the file dialog
#define IDE_PROJECT_FILE ".project"

typedef struct ide_project {
    char main[IDE_PATH_MAX];      // relative to the project folder; default "main.lua"
    char args[IDE_PATH_MAX];      // passed to the program, split on blanks; default ""
    char **tabs; int ntabs;       // relative paths, in order
    int active;                   // index into tabs, -1 none
    char **expanded; int nexpanded;  // relative folder paths open in the tree
    char **extra; int nextra;     // lines kept as they were: unknown keys, comments, blanks
} ide_project;

void ide_project_init(ide_project *p);            // the defaults
void ide_project_free(ide_project *p);
// Parse text (not NUL-terminated, len bytes) over the defaults. Bad lines are reported on
// stderr ("<where>:<line>: ...") and dropped, or kept in extra when they are no key = value
// line; returns 0, or -1 ENOMEM.
int ide_project_parse(ide_project *p, const char *text, size_t len, const char *where);
// The file's text (malloc'd, NUL-terminated): main, args, tab..., active, expanded..., then
// the extra lines. NULL ENOMEM.
char *ide_project_format(const ide_project *p);
int ide_project_add_tab(ide_project *p, const char *rel);      // 0, or -1 (ENOMEM, EINVAL)
int ide_project_add_expanded(ide_project *p, const char *rel);
// A project-relative path: not empty, not absolute, no ".." component, fits IDE_PATH_MAX.
int ide_project_path_ok(const char *rel);

#endif
