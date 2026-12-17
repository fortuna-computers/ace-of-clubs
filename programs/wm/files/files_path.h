// files_path.h: the file manager's path rules. Pure string work: no file
// system calls, except through the callback of fp_copy_name.
#ifndef FILES_PATH_H
#define FILES_PATH_H

#include <stdbool.h>
#include <stddef.h>

#define FP_PATH_MAX 256   // longest path the file manager builds, with the NUL
#define FP_NAME_MAX 255   // longest file name

// The volume of an absolute path: its first component ("/sd/a/b" -> "sd"),
// "" for "/". Writes into out (size n); -1 and errno ENAMETOOLONG.
int fp_volume(const char *path, char *out, size_t n);
bool fp_same_volume(const char *a, const char *b);
// "/" or under "/sys": places the file manager never changes.
bool fp_read_only(const char *path);
// path is dir or below it (whole components: "/sd/ab" is not inside "/sd/a").
bool fp_inside(const char *dir, const char *path);
// home is set (not "" or "/") and path is home or below it (whole components).
bool fp_under_home(const char *home, const char *path);
// What follows home in path: "" for home itself, "/a/b" below it. Only for a
// path fp_under_home accepts; a trailing "/" in home is ignored.
const char *fp_home_rest(const char *home, const char *path);
// Not "", ".", "..", no '/', at most FP_NAME_MAX bytes.
bool fp_valid_name(const char *name);
// dir + "/" + name ("/" + name when dir is "/"). -1 and ENAMETOOLONG.
int fp_join(char *out, size_t n, const char *dir, const char *name);
// The folder of path; "/" stays "/". -1 and ENAMETOOLONG.
int fp_parent(char *out, size_t n, const char *path);
// Two lists of volume names (the roots now in the tree, the entries of "/" now):
// drop[i] is true when old[i] is no longer listed, add[j] when cur[j] is not
// in old. Both arrays are written in full.
void fp_roots_diff(const char *const *old, int n_old, const char *const *cur, int n_cur,
                   bool *drop, bool *add);
// "name" if exists(dir/name) is false, else "Copy of name", then
// "Copy (2) of name" ... "Copy (99) of name"; -1 and EEXIST past that,
// ENAMETOOLONG if a candidate does not fit.
int fp_copy_name(char *out, size_t n, const char *dir, const char *name,
                 bool (*exists)(const char *path));

#endif
