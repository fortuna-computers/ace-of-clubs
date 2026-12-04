// Path handling for kshell's current directory: plain C, no ESP-IDF,
// host-tested. The VFS only takes absolute paths, so kshell resolves every
// path against its current directory first.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#define KSHELL_PATH_MAX 256   // bytes, '\0' included

// Resolve path (absolute, or relative to cwd) into a clean absolute path:
// no ".", "..", repeated or trailing slashes. ".." at the root stays at the
// root. An empty path gives cwd. False if the path does not fit in size
// bytes ('\0' included) at any step, even a step later undone by "..";
// out is then undefined.
bool kshell_path_resolve(const char *cwd, const char *path, char *out, size_t size);
