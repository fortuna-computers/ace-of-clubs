// path_util: path helpers the programs share (16.26b).
#ifndef PATH_UTIL_H
#define PATH_UTIL_H

// The last component of path: what follows the last '/'. A path ending in '/' (or one with
// no '/') is returned whole: "/a/b" -> "b", "b" -> "b", "/a/b/" -> "/a/b/", "/" -> "/".
const char *path_base(const char *path);

#endif
