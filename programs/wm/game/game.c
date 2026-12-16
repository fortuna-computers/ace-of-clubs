// game: runs a Lua game the LÖVE way (task 9.17g2): the script defines the callbacks
// in `game` and never calls game.run(); this program does.
//
//   game PATH      PATH is a folder (its main.lua, else main.tl, runs) or a
//                  script (.lua, or .tl: type-checked first, 5.4j)
//
// It changes to the script's folder (so relative image paths work) and starts
// /sys/sh/lua with a -e line that loads the module, runs the script and calls
// game.run(). Lua is not linked in: it is in the ROM once. Exit status: the
// child's (128 + signal when killed); 2 for a bad command line or path.
#include <errno.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define LUA "/sys/sh/lua"

extern char **environ;

// Append s to out as a Lua string literal (the C equivalent of %q).
static void quote(char *out, size_t size, const char *s)
{
    size_t n = strlen(out);
    if (n + 2 < size)
        out[n++] = '"';
    for (; *s && n + 3 < size; s++) {
        if (*s == '\\' || *s == '"') {
            out[n++] = '\\';
            out[n++] = *s;
        } else if (*s == '\n') {
            out[n++] = '\\';
            out[n++] = 'n';
        } else if (*s == '\r') {
            out[n++] = '\\';
            out[n++] = 'r';
        } else if (*s == '\0') {
            break;
        } else {
            out[n++] = *s;
        }
    }
    if (n + 1 < size)
        out[n++] = '"';
    out[n] = '\0';
}

// True when s ends with suffix, ignoring case (".TL" runs as Teal too).
static int ends_with(const char *s, const char *suffix)
{
    size_t n = strlen(s), m = strlen(suffix);
    return n >= m && strcasecmp(s + n - m, suffix) == 0;
}

static int fail(const char *what, const char *path, int err)
{
    if (err)
        fprintf(stderr, "game: %s: %s: %s\n", what, path, strerror(err));
    else
        fprintf(stderr, "game: %s: %s\n", what, path);
    return 2;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: game PATH\n");
        return 2;
    }
    char path[256];
    snprintf(path, sizeof path, "%s", argv[1]);
    size_t n = strlen(path);
    while (n > 1 && path[n - 1] == '/')
        path[--n] = '\0';

    struct stat st;
    if (stat(path, &st) < 0)
        return fail("cannot open", path, errno);

    char dir[256];
    char script[256];
    const char *title;          // arg[0]: the window's title comes from it
    const char *slash = strrchr(path, '/');
    if (S_ISDIR(st.st_mode)) {
        snprintf(dir, sizeof dir, "%s", path);
        title = slash ? slash + 1 : path;
        // main.lua first, so a folder with both runs as it always did
        char main_path[300];
        snprintf(main_path, sizeof main_path, "%s/main.lua", path);
        if (stat(main_path, &st) == 0) {
            snprintf(script, sizeof script, "main.lua");
        } else {
            snprintf(main_path, sizeof main_path, "%s/main.tl", path);
            if (stat(main_path, &st) < 0)
                return fail("no main.lua or main.tl in", path, 0);
            snprintf(script, sizeof script, "main.tl");
        }
    } else {
        if (slash == NULL) {
            snprintf(dir, sizeof dir, ".");
        } else if (slash == path) {
            snprintf(dir, sizeof dir, "/");
        } else {
            snprintf(dir, sizeof dir, "%.*s", (int)(slash - path), path);
        }
        snprintf(script, sizeof script, "%s", slash ? slash + 1 : path);
        title = script;
    }
    int teal = ends_with(script, ".tl");
    if (teal && ends_with(script, ".d.tl"))
        return fail("a declaration file can't run", path, 0);
    if (chdir(dir) < 0)
        return fail("cannot enter", dir, errno);

    // A Teal script goes through /sys/lualib/tl_run.lua: it type-checks first
    // and exits 1 with the errors before the window opens.
    char code[512] = "game = require 'game'; arg = {[0]=";
    quote(code, sizeof code, title);
    strncat(code, teal ? "}; require 'tl_run'(" : "}; dofile(", sizeof code - strlen(code) - 1);
    quote(code, sizeof code, script);
    strncat(code, "); game.run()", sizeof code - strlen(code) - 1);

    char *args[] = { LUA, "-e", code, NULL };
    pid_t pid;
    int r = posix_spawn(&pid, LUA, NULL, NULL, args, environ);
    if (r != 0)
        return fail("cannot start " LUA, "", r);
    int status;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR)
            return fail("waitpid", "", errno);
    }
    if (WIFEXITED(status))
        return WEXITSTATUS(status);
    return 128 + WTERMSIG(status);
}
