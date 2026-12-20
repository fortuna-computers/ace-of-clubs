// open_util.h: which program opens a file (a built-in table, not a config file), shared by Files and ftpwin.
#ifndef OPEN_UTIL_H
#define OPEN_UTIL_H

#include <stdbool.h>
#include <stddef.h>

typedef enum { OPEN_NOTEPAD, OPEN_TERM, OPEN_HEXEDIT, OPEN_IMGVIEW, OPEN_MDVIEW, OPEN_PLAYER, OPEN_FROTZ, OPEN_CHIP8, OPEN_SELF } open_opener;

// head = the file's first bytes (up to 512; n may be 0 for an empty file).
// exec: the file has an execute bit (ELF or `#!`), whatever its name: it runs in the terminal, or by itself
// (OPEN_SELF) when gui says it is a window program (open_is_gui).
// Otherwise a picture (`.png .jpg .jpeg .gif .bmp .fvb .fvb.gz`) in imgview, `.md` in mdview, `.wav` in player, a Z-code story (`.z1`-`.z8`, `.zblorb`, `.zlb`) in frotz, a CHIP-8 ROM (`.ch8 .sc8 .xo8`) in chip8, a text extension in the notepad (compared
// case-insensitively); otherwise a NUL in head means hexedit, else notepad.
open_opener open_with(const char *name, const unsigned char *head, size_t n, bool exec, bool gui);
// NULL for OPEN_SELF (the file is its own program); otherwise "/sys/wm/notepad", "/sys/wm/term", "/sys/wm/hexedit", "/sys/wm/imgview", "/sys/wm/mdview", "/sys/wm/player", "/sys/wm/frotz" or "/sys/wm/chip8".
const char *open_prog(open_opener o);

// True if the executable at `path` is a window program: an ELF with a section named ".ace.gui"
// (WM_GUI_PROGRAM() in <wm_client.h>), a "#!" script whose interpreter is such an ELF (one level), or a
// script with a line `-- ace: gui` or `# ace: gui` in `head`. head/n: the file's first bytes (up to 512).
bool open_is_gui(const char *path, const unsigned char *head, size_t n);

// Open path in the program the table picks, as File Manager does: read its first 512 bytes,
// exec = regular file with X_OK, gui only when exec, then posix_spawn(prog, {prog, path})
// (just {path} for OPEN_SELF) in a new process group (POSIX_SPAWN_SETPGROUP, 0).
// Returns 0, or an errno: the open() of path failing, or posix_spawn's error. *prog (when
// not NULL) is set to the program it tried (path itself for OPEN_SELF; NULL when path could
// not be read). The caller reaps its children and shows the error.
int open_file(const char *path, const char **prog);

#endif
