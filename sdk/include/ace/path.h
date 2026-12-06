// Ace of Clubs: path handling, the kernel's own, shared with programs.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#define ACE_PATH_SIZE 256   // bytes for a path, '\0' included: the longest the kernel takes

// Resolve path (absolute, or relative to cwd) into a clean absolute path:
// no ".", "..", repeated or trailing slashes. ".." at the root stays at the
// root. An empty path gives cwd. False if the path does not fit in size
// bytes ('\0' included) at any step, even one later undone by "..";
// out is then undefined. Pure string work: nothing is looked up on disk.
bool ace_path_resolve(const char *cwd, const char *path, char *out, size_t size);
