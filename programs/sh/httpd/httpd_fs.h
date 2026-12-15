// httpd's file system work that is worth testing on the host (task 8.6b3): removing a
// folder tree. POSIX calls only.
#pragma once
#include <stddef.h>

// Removes path: a file, or a folder with everything in it, depth first, without
// recursion (the stack stays small however deep the tree). Holds one
// directory fd at a time (a process has 16), so the depth is limited only by the path
// length. Returns 0, or the errno of the first failure with its path in failed (size
// bytes); what was removed before it stays removed.
int httpd_remove_tree(const char *path, char *failed, size_t size);
