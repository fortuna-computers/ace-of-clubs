// Open files per mount, read from the text of ESP-IDF's esp_vfs_dump_fds().
// Plain C, host-tested in test/test_fs_fds.c.
//
// The VFS keeps its fd table private; dumping it is the only public way to
// see which files are open on a mount. Each open file is one line:
//   (/sd) - 0x3 - 0x0     path prefix, fd seen by programs, fd seen by FAT
#pragma once

#include <stddef.h>

// Find the fds (as programs see them) open on the mount at prefix, e.g.
// "/sd". Fills fds[] with up to max of them and returns how many there are
// (which may be more than max). Other prefixes ("/sd2" for "/sd") and lines
// that are not fd lines are ignored.
size_t fs_fds_find(const char *dump, const char *prefix, int *fds, size_t max);
