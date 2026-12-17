// files_gui.h: does a program need no terminal? (9.22)
#ifndef FILES_GUI_H
#define FILES_GUI_H

#include <stdbool.h>
#include <stddef.h>

// True if the executable at `path` is a window program: an ELF with a section named ".ace.gui"
// (WM_GUI_PROGRAM() in <wm_client.h>), a "#!" script whose interpreter is such an ELF (one level), or a
// script with a line `-- ace: gui` or `# ace: gui` in `head`. head/n: the file's first bytes (up to 512).
bool fg_is_gui(const char *path, const unsigned char *head, size_t n);

#endif
