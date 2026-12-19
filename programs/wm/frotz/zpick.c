#include "zpick.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define INDEX_MAX 16384     // bytes of zcode.txt read; a longer one is refused
#define INDEX_ENTRIES 128

static void log_bad(int line, const char *why, void *user)
{
    fprintf(stderr, "frotz: zcode.txt:%d: %s\n", line, why);
    (void)user;
}

// zcode.txt of dir parsed into idx: its entries, 0 when there is none or it is unusable.
static int read_index(const char *dir, zi_entry *idx)
{
    char path[320];
    snprintf(path, sizeof path, "%s/zcode.txt", dir);
    FILE *f = fopen(path, "r");
    if (f == NULL) {
        if (errno != ENOENT)
            fprintf(stderr, "frotz: can't open %s: %s\n", path, strerror(errno));
        return 0;
    }
    char *text = malloc(INDEX_MAX + 1);
    if (text == NULL) {
        fclose(f);
        return 0;
    }
    size_t n = fread(text, 1, INDEX_MAX + 1, f);
    int err = ferror(f) ? errno : 0;
    fclose(f);
    int count = 0;
    if (err != 0)
        fprintf(stderr, "frotz: can't read %s: %s\n", path, strerror(err));
    else if (n > INDEX_MAX)
        fprintf(stderr, "frotz: %s is longer than %d bytes: ignored\n", path, INDEX_MAX);
    else {
        text[n] = '\0';
        count = zi_parse(text, idx, INDEX_ENTRIES, log_bad, NULL);
    }
    free(text);
    return count;
}

static int by_title(const void *a, const void *b)
{
    const zi_entry *x = a, *y = b;
    int r = strcasecmp(x->title, y->title);
    return r ? r : strcmp(x->file, y->file);
}

int zpick_scan(const char *dir, zi_entry *out, int max)
{
    DIR *d = opendir(dir);
    if (d == NULL)
        return -1;
    zi_entry *idx = malloc(INDEX_ENTRIES * sizeof *idx);
    if (idx == NULL) {
        closedir(d);
        errno = ENOMEM;
        return -1;
    }
    int nidx = read_index(dir, idx);
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (!zi_is_story(e->d_name))
            continue;
        if (strlen(e->d_name) >= ZI_FILE_MAX) {
            fprintf(stderr, "frotz: %s/%s: file name too long, skipped\n", dir, e->d_name);
            continue;
        }
        if (n >= max) {
            fprintf(stderr, "frotz: %s: more than %d stories, the rest are skipped\n", dir, max);
            break;
        }
        const char *title = zi_title(idx, nidx, e->d_name);
        if (title == NULL)
            title = e->d_name;          // shorter than ZI_FILE_MAX, so it fits a title too
        memcpy(out[n].file, e->d_name, strlen(e->d_name) + 1);
        memcpy(out[n].title, title, strlen(title) + 1);
        n++;
    }
    closedir(d);
    free(idx);
    qsort(out, (size_t)n, sizeof *out, by_title);
    return n;
}
