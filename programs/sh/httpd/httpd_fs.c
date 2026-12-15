// httpd's file system work (task 8.6b3); see httpd_fs.h. Host-tested.
#include "httpd_fs.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define TREE_PATH_MAX 512   // longer than a request path: a tree may hold deeper names

// The first entry of the folder buf other than "." and "..", into name; 1 if found,
// 0 if the folder is empty, -1 on an error (errno). The folder is closed again before
// returning, so a walk holds one directory fd at a time.
static int first_entry(const char *buf, char *name, size_t size)
{
    DIR *d = opendir(buf);
    if (d == NULL)
        return -1;
    struct dirent *de;
    int found = 0;
    errno = 0;
    while ((de = readdir(d)) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0)
            continue;
        snprintf(name, size, "%s", de->d_name);
        found = 1;
        break;
    }
    int err = errno;
    closedir(d);
    if (!found && err != 0) {
        errno = err;
        return -1;
    }
    return found;
}

// buf holds the path (base bytes); it is extended in place for the entries below it.
// A loop, not recursion: the program's stack is 8 KB and a tree can be deep. Each step
// looks at the deepest path in buf: a folder with an entry left goes one level down,
// anything else is removed and buf goes back up to its parent. Returns 0 (buf restored)
// or an errno, buf then naming what failed.
static int remove_walk(char *buf, size_t base)
{
    size_t len = base;
    char name[256];
    for (;;) {
        struct stat st;
        if (stat(buf, &st) != 0)
            return errno;
        if (S_ISDIR(st.st_mode)) {
            int r = first_entry(buf, name, sizeof name);
            if (r < 0)
                return errno;
            if (r > 0) {
                size_t nlen = strlen(name);
                if (len + 1 + nlen + 1 > TREE_PATH_MAX)
                    return ENAMETOOLONG;
                buf[len] = '/';
                memcpy(buf + len + 1, name, nlen + 1);
                len += 1 + nlen;
                continue;
            }
            if (rmdir(buf) != 0)
                return errno;
        } else if (unlink(buf) != 0) {
            return errno;
        }
        if (len == base)
            return 0;
        // A name holds no '/', so the last one is the one added for it.
        char *slash = strrchr(buf, '/');
        *slash = '\0';
        len = (size_t)(slash - buf);
    }
}

int httpd_remove_tree(const char *path, char *failed, size_t size)
{
    char buf[TREE_PATH_MAX];
    size_t len = strlen(path);
    int err;
    if (len >= sizeof buf) {
        snprintf(buf, sizeof buf, "%s", path);
        err = ENAMETOOLONG;
    } else {
        memcpy(buf, path, len + 1);
        err = remove_walk(buf, len);
    }
    if (err != 0)
        snprintf(failed, size, "%s", buf);
    return err;
}
