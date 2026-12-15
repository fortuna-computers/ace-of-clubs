// Host test for httpd_fs.c, on a temporary folder.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#include "httpd_fs.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static void touch(const char *dir, const char *name)
{
    char p[1024];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) {
        write(fd, "x\n", 2);
        close(fd);
    }
}

static int exists(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0;
}

int main(void)
{
    char root[] = "/tmp/test_httpd_fs.XXXXXX";
    if (mkdtemp(root) == NULL) {
        perror("mkdtemp");
        return 1;
    }
    char p[1024], why[600];

    // a file
    touch(root, "f.txt");
    snprintf(p, sizeof p, "%s/f.txt", root);
    CHECK(httpd_remove_tree(p, why, sizeof why) == 0 && !exists(p));

    // missing: ENOENT, naming it
    CHECK(httpd_remove_tree(p, why, sizeof why) == ENOENT && strcmp(why, p) == 0);

    // an empty folder
    snprintf(p, sizeof p, "%s/empty", root);
    mkdir(p, 0755);
    CHECK(httpd_remove_tree(p, why, sizeof why) == 0 && !exists(p));

    // three levels with files
    snprintf(p, sizeof p, "%s/t", root);
    mkdir(p, 0755);
    touch(p, "a");
    touch(p, "b c");
    snprintf(p, sizeof p, "%s/t/d1", root);
    mkdir(p, 0755);
    touch(p, "x");
    snprintf(p, sizeof p, "%s/t/d1/d2", root);
    mkdir(p, 0755);
    touch(p, "y");
    touch(p, "z");
    snprintf(p, sizeof p, "%s/t/d1/d2/d3", root);
    mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/t", root);
    CHECK(httpd_remove_tree(p, why, sizeof why) == 0 && !exists(p));

    // deep: 40 levels with fewer fds than levels
    snprintf(p, sizeof p, "%s/deep", root);
    mkdir(p, 0755);
    size_t len = strlen(p);
    for (int i = 0; i < 40; i++) {
        len += (size_t)snprintf(p + len, sizeof p - len, "/%d", i % 10);
        mkdir(p, 0755);
        touch(p, "f");
    }
    struct rlimit old, lim;
    getrlimit(RLIMIT_NOFILE, &old);
    lim = old;
    lim.rlim_cur = 16;
    setrlimit(RLIMIT_NOFILE, &lim);
    snprintf(p, sizeof p, "%s/deep", root);
    CHECK(httpd_remove_tree(p, why, sizeof why) == 0 && !exists(p));
    setrlimit(RLIMIT_NOFILE, &old);

    // a failure mid-way names the entry (a folder that can't be written)
    if (geteuid() != 0) {
        snprintf(p, sizeof p, "%s/ro", root);
        mkdir(p, 0755);
        touch(p, "keep");
        chmod(p, 0555);
        CHECK(httpd_remove_tree(p, why, sizeof why) == EACCES);
        snprintf(p, sizeof p, "%s/ro/keep", root);
        CHECK(strcmp(why, p) == 0 && exists(p));
        snprintf(p, sizeof p, "%s/ro", root);
        chmod(p, 0755);
        CHECK(httpd_remove_tree(p, why, sizeof why) == 0);
    }

    // a path too long
    char longp[700];
    memset(longp, 'a', sizeof longp - 1);
    longp[sizeof longp - 1] = '\0';
    CHECK(httpd_remove_tree(longp, why, sizeof why) == ENAMETOOLONG);

    rmdir(root);
    CHECK(!exists(root));
    printf("test_httpd_fs: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
