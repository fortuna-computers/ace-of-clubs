// zpick: the stories of a folder for the picker (task 14.28e): the story files in it, titled by
// its zcode.txt (zcode_index.h) or by their names, sorted by title.
#ifndef ZPICK_H
#define ZPICK_H

#include <stddef.h>

#include "zcode_index.h"

#define ZPICK_MAX 64

// Fills out (up to max) with the stories of dir. Returns their number, or -1 with errno set
// when dir can't be read. A bad zcode.txt line is reported on stderr and skipped; a missing
// zcode.txt is normal (titles are the file names).
int zpick_scan(const char *dir, zi_entry *out, int max);

#endif
