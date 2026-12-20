// Path rules of sshd's SFTP server (task 14.12d). Pure C, host-tested.
// The tree the client sees: `/` lists `sd` and `sys`; `/sys` and `/` are read-only.
#pragma once
#include <stddef.h>

#define SP_PATH_MAX 256   // longest canonical path, with the NUL

// Canonical form of `path` (len bytes, not NUL-terminated): relative paths start at
// `home`, `.` and empty parts vanish, `..` removes the part before it (never above `/`).
// 0 on success; -1 when the result does not fit `cap` bytes or `home` is not absolute.
int sp_canon(const char *home, const char *path, size_t len, char *out, size_t cap);

// 1 when a canonical path may be written to (created, changed, removed): `/sd` and below. Else 0 and
// *why (when not NULL) points to the text for the client: "/sys is read-only".
int sp_writable(const char *canon, const char **why);

// 1 for `/`, `/sd` and `/sys`: the mount points, which can't be removed or renamed.
int sp_is_mount(const char *canon);

// Joins a canonical folder and a name into out; 0, or -1 when it does not fit.
int sp_join(const char *dir, const char *name, char *out, size_t cap);
