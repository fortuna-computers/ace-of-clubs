// gopherwin: the 12x12 icons of the menu item types, as FVB images built in memory.
#pragma once

#include <stddef.h>

// The icon name of a gopher item type ("dir", "txt", ..., "unknown" for any other).
const char *gicon_name(char type);

// The FVB image (header and pixels, *n bytes) of an icon name, or NULL for a name
// that is not an icon. Built on first use; valid for the life of the program.
const void *gicon_fvb(const char *name, size_t *n);
