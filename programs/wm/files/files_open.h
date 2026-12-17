// files_open.h: which program opens a file (a built-in table, not a config file).
#ifndef FILES_OPEN_H
#define FILES_OPEN_H

#include <stdbool.h>
#include <stddef.h>

typedef enum { FO_NOTEPAD, FO_TERM, FO_HEXEDIT, FO_PIXED, FO_MDVIEW, FO_PLAYER, FO_SELF } fo_opener;

// head = the file's first bytes (up to 512; n may be 0 for an empty file).
// exec: the file has an execute bit (ELF or `#!`), whatever its name: it runs in the terminal, or by itself
// (FO_SELF) when gui says it is a window program (files_gui.h).
// Otherwise `.fvb` in pixed, `.md` in mdview, `.wav` in player, a text extension in the notepad (compared
// case-insensitively); otherwise a NUL in head means hexedit, else notepad.
fo_opener fo_open_with(const char *name, const unsigned char *head, size_t n, bool exec, bool gui);
// NULL for FO_SELF (the file is its own program); otherwise "/sys/wm/notepad", "/sys/wm/term", "/sys/wm/hexedit", "/sys/wm/pixed" "/sys/wm/mdview" or "/sys/wm/player".
const char *fo_opener_path(fo_opener o);

#endif
