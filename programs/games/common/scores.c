#include "scores.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_LINES 64
#define LINE_MAX_LEN 96

static void path_of(char *buf, size_t n, bool tmp)
{
    const char *home = getenv("HOME");
    if (home == NULL || home[0] == '\0')
        home = "/sd/home";
    snprintf(buf, n, "%s/%s", home, tmp ? ".scores.tmp" : ".scores");
}

// Reads the file into lines; the count (0 when it is missing).
static int read_lines(char lines[][LINE_MAX_LEN])
{
    char path[256];
    path_of(path, sizeof path, false);
    FILE *f = fopen(path, "r");
    if (f == NULL)
        return 0;
    int n = 0;
    while (n < MAX_LINES && fgets(lines[n], LINE_MAX_LEN, f) != NULL) {
        size_t len = strlen(lines[n]);
        while (len > 0 && (lines[n][len - 1] == '\n' || lines[n][len - 1] == '\r'))
            lines[n][--len] = '\0';
        if (len > 0)
            n++;
    }
    fclose(f);
    return n;
}

// The line of game, or -1; *value is its number.
static int find(char lines[][LINE_MAX_LEN], int n, const char *game, long *value)
{
    size_t gl = strlen(game);
    for (int i = 0; i < n; i++) {
        if (strncmp(lines[i], game, gl) == 0 && lines[i][gl] == ' ') {
            *value = strtol(lines[i] + gl + 1, NULL, 10);
            return i;
        }
    }
    return -1;
}

long scores_get(const char *game)
{
    static char lines[MAX_LINES][LINE_MAX_LEN];
    int n = read_lines(lines);
    long v = 0;
    return find(lines, n, game, &v) < 0 ? 0 : v;
}

int scores_put(const char *game, long value, bool lower_is_better)
{
    static char lines[MAX_LINES][LINE_MAX_LEN];
    int n = read_lines(lines);
    long old = 0;
    int at = find(lines, n, game, &old);
    if (at >= 0 && !(lower_is_better ? value < old : value > old))
        return 0;
    if (at < 0) {
        if (n == MAX_LINES) {
            fprintf(stderr, "scores: too many lines\n");
            errno = ENOSPC;
            return -1;
        }
        at = n++;
    }
    snprintf(lines[at], LINE_MAX_LEN, "%s %ld", game, value);

    char path[256], tmp[256];
    path_of(path, sizeof path, false);
    path_of(tmp, sizeof tmp, true);
    FILE *f = fopen(tmp, "w");
    if (f == NULL) {
        fprintf(stderr, "scores: %s: %s\n", tmp, strerror(errno));
        return -1;
    }
    for (int i = 0; i < n; i++)
        fprintf(f, "%s\n", lines[i]);
    int err = 0;
    if (ferror(f) || fclose(f) != 0)
        err = errno ? errno : EIO;
    if (err == 0 && rename(tmp, path) != 0)
        err = errno;
    if (err != 0) {
        fprintf(stderr, "scores: %s: %s\n", path, strerror(err));
        remove(tmp);
        errno = err;
        return -1;
    }
    return 1;
}
