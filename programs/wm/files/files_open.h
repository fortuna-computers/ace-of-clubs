// files_open.h: which program opens a file (a built-in table, not a config file).
#ifndef FILES_OPEN_H
#define FILES_OPEN_H

#include <stdbool.h>
#include <stddef.h>

typedef enum { FO_NOTEPAD, FO_TERM, FO_HEXEDIT, FO_PIXED, FO_MDVIEW, FO_PLAYER } fo_opener;

// head = the file's first bytes (up to 512; n may be 0 for an empty file).
// exec: the file has an execute bit; it runs in the terminal (ELF or `#!`), whatever its name.
// Otherwise `.fvb` in pixed, `.md` in mdview, `.wav` in player, a text extension in the notepad (compared
// case-insensitively); otherwise a NUL in head means hexedit, else notepad.
fo_opener fo_open_with(const char *name, const unsigned char *head, size_t n, bool exec);
// "/sys/wm/notepad", "/sys/wm/term", "/sys/wm/hexedit", "/sys/wm/pixed" "/sys/wm/mdview" or "/sys/wm/player".
const char *fo_opener_path(fo_opener o);

#endif
