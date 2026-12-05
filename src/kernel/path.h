// Path handling: turn a path that may be relative into a clean absolute one.
// The VFS takes only absolute paths, so the kernel (a process's current
// directory) and kshell resolve paths before using them. Pure C, no ESP-IDF.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#define PATH_SIZE 256   // bytes for a path, '\0' included: the longest the kernel takes

// Resolve path (absolute, or relative to cwd) into a clean absolute path:
// no ".", "..", repeated or trailing slashes. ".." at the root stays at the
// root. An empty path gives cwd. False if the path does not fit in size
// bytes ('\0' included) at any step, even a step later undone by "..";
// out is then undefined.
bool path_resolve(const char *cwd, const char *path, char *out, size_t size);
