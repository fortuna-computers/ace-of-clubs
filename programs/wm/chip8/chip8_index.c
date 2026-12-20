#include "chip8_index.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "chip8_cpu.h"

#define INDEX_BYTES 16384       // bytes of chip8.txt read; a longer one is refused
#define INDEX_ENTRIES 128

static const char *const quirk_names[] = { "vfreset", "memory", "vblank", "clip", "shift", "jump" };

int ci_mode_named(const char *s)
{
    if (strcmp(s, "chip8") == 0) return CH8_CHIP8;
    if (strcmp(s, "schip") == 0) return CH8_SCHIP;
    if (strcmp(s, "xochip") == 0) return CH8_XOCHIP;
    return -1;
}

int ci_mode_of_path(const char *path)
{
    const char *dot = strrchr(path, '.');
    if (dot != NULL && strcasecmp(dot, ".sc8") == 0) return CH8_SCHIP;
    if (dot != NULL && strcasecmp(dot, ".xo8") == 0) return CH8_XOCHIP;
    return CH8_CHIP8;
}

bool ci_is_rom(const char *name)
{
    const char *dot = strrchr(name, '.');
    return dot != NULL && dot != name &&
           (strcasecmp(dot, ".ch8") == 0 || strcasecmp(dot, ".sc8") == 0 || strcasecmp(dot, ".xo8") == 0);
}

const char *ci_apply_quirks(const char *list, unsigned *q, char *buf, size_t size)
{
    // No strtok in the ABI: walk the list by hand.
    for (const char *p = list; *p != '\0';) {
        size_t len = strcspn(p, ",");
        char item[16];
        if (len >= sizeof item || len < 2 || (p[0] != '+' && p[0] != '-')) {
            snprintf(buf, size, "'%.*s' is not +name or -name", (int)len, p);
            return buf;
        }
        memcpy(item, p, len);
        item[len] = '\0';
        unsigned bit = 0;
        for (unsigned k = 0; k < sizeof quirk_names / sizeof *quirk_names; k++)
            if (strcmp(item + 1, quirk_names[k]) == 0)
                bit = 1u << k;
        if (bit == 0) {
            snprintf(buf, size, "unknown quirk '%s'", item + 1);
            return buf;
        }
        if (item[0] == '+') *q |= bit; else *q &= ~bit;
        p += len + (p[len] == ',');
    }
    return NULL;
}

// Splits the next whitespace-delimited word off *s (len set); NULL at the end of the line.
static const char *word(const char **s, const char *end, size_t *len)
{
    while (*s < end && isspace((unsigned char)**s))
        (*s)++;
    if (*s >= end)
        return NULL;
    const char *w = *s;
    while (*s < end && !isspace((unsigned char)**s))
        (*s)++;
    *len = (size_t)(*s - w);
    return w;
}

// Fills e from one trimmed line; NULL when fine, else why not.
static const char *parse_line(const char *s, const char *end, ci_entry *e)
{
    const char *w[4];
    size_t l[4];
    for (int k = 0; k < 4; k++)
        if ((w[k] = word(&s, end, &l[k])) == NULL)
            return "needs FILE MODE IPF QUIRKS TITLE";
    while (s < end && isspace((unsigned char)*s))
        s++;
    size_t tlen = (size_t)(end - s);
    if (tlen == 0)
        return "needs FILE MODE IPF QUIRKS TITLE";
    if (l[0] >= CI_FILE_MAX)
        return "file name too long";
    if (tlen >= CI_TITLE_MAX)
        return "title too long";
    char tmp[CI_QUIRKS_MAX];
    if (l[1] >= sizeof tmp || l[2] >= sizeof tmp || l[3] >= sizeof tmp)
        return "field too long";
    e->mode = -1;
    if (!(l[1] == 1 && w[1][0] == '-')) {
        memcpy(tmp, w[1], l[1]);
        tmp[l[1]] = '\0';
        if ((e->mode = ci_mode_named(tmp)) < 0)
            return "bad mode (chip8, schip, xochip or -)";
    }
    e->ipf = 0;
    if (!(l[2] == 1 && w[2][0] == '-')) {
        memcpy(tmp, w[2], l[2]);
        tmp[l[2]] = '\0';
        char *stop;
        long n = strtol(tmp, &stop, 10);
        if (*stop != '\0' || n < 1 || n > CI_IPF_MAX)
            return "bad IPF (1 to 50000 or -)";
        e->ipf = (int)n;
    }
    e->quirks[0] = '\0';
    if (!(l[3] == 1 && w[3][0] == '-')) {
        memcpy(tmp, w[3], l[3]);
        tmp[l[3]] = '\0';
        unsigned dummy = 0;
        char msg[48];
        if (ci_apply_quirks(tmp, &dummy, msg, sizeof msg) != NULL)
            return "bad quirks (+name,-name or -)";
        memcpy(e->quirks, tmp, l[3] + 1);
    }
    memcpy(e->file, w[0], l[0]);
    e->file[l[0]] = '\0';
    memcpy(e->title, s, tlen);
    e->title[tlen] = '\0';
    return NULL;
}

int ci_parse(const char *text, ci_entry *out, int max, ci_bad_cb bad, void *user)
{
    int n = 0, line = 0;
    while (*text) {
        const char *nl = strchr(text, '\n');
        size_t len = nl ? (size_t)(nl - text) : strlen(text);
        const char *next = nl ? nl + 1 : text + len;
        line++;
        while (len > 0 && isspace((unsigned char)text[len - 1]))
            len--;
        while (len > 0 && isspace((unsigned char)*text)) {
            text++;
            len--;
        }
        if (len == 0 || *text == '#') {
            text = next;
            continue;
        }
        ci_entry e;
        const char *why = parse_line(text, text + len, &e);
        if (why == NULL && n >= max)
            why = "too many ROMs";
        if (why != NULL) {
            if (bad)
                bad(line, why, user);
        } else {
            out[n++] = e;
        }
        text = next;
    }
    return n;
}

const ci_entry *ci_find(const ci_entry *e, int n, const char *file)
{
    for (int i = 0; i < n; i++)
        if (strcmp(e[i].file, file) == 0)
            return &e[i];
    return NULL;
}

static void log_bad(int line, const char *why, void *user)
{
    (void)user;
    fprintf(stderr, "chip8: chip8.txt:%d: %s\n", line, why);
}

int ci_read_index(const char *dir, ci_entry *out, int max)
{
    char path[320];
    snprintf(path, sizeof path, "%s/chip8.txt", dir);
    FILE *f = fopen(path, "r");
    if (f == NULL) {
        if (errno != ENOENT)
            fprintf(stderr, "chip8: can't open %s: %s\n", path, strerror(errno));
        return 0;
    }
    char *text = malloc(INDEX_BYTES + 1);
    if (text == NULL) {
        fclose(f);
        return 0;
    }
    size_t n = fread(text, 1, INDEX_BYTES + 1, f);
    int err = ferror(f) ? errno : 0;
    fclose(f);
    int count = 0;
    if (err != 0)
        fprintf(stderr, "chip8: can't read %s: %s\n", path, strerror(err));
    else if (n > INDEX_BYTES)
        fprintf(stderr, "chip8: %s is longer than %d bytes: ignored\n", path, INDEX_BYTES);
    else {
        text[n] = '\0';
        count = ci_parse(text, out, max, log_bad, NULL);
    }
    free(text);
    return count;
}

static int by_title(const void *a, const void *b)
{
    const ci_entry *x = a, *y = b;
    int r = strcasecmp(x->title, y->title);
    return r ? r : strcmp(x->file, y->file);
}

int ci_scan(const char *dir, ci_entry *out, int max)
{
    DIR *d = opendir(dir);
    if (d == NULL)
        return -1;
    ci_entry *idx = malloc(INDEX_ENTRIES * sizeof *idx);
    if (idx == NULL) {
        closedir(d);
        errno = ENOMEM;
        return -1;
    }
    int nidx = ci_read_index(dir, idx, INDEX_ENTRIES);
    int n = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (!ci_is_rom(de->d_name))
            continue;
        if (strlen(de->d_name) >= CI_FILE_MAX) {
            fprintf(stderr, "chip8: %s/%s: file name too long, skipped\n", dir, de->d_name);
            continue;
        }
        if (n >= max) {
            fprintf(stderr, "chip8: %s: more than %d ROMs, the rest are skipped\n", dir, max);
            break;
        }
        const ci_entry *found = ci_find(idx, nidx, de->d_name);
        if (found != NULL) {
            out[n] = *found;
        } else {
            memset(&out[n], 0, sizeof out[n]);
            out[n].mode = -1;
            memcpy(out[n].file, de->d_name, strlen(de->d_name) + 1);
            memcpy(out[n].title, de->d_name, strnlen(de->d_name, CI_TITLE_MAX - 1));
        }
        n++;
    }
    closedir(d);
    free(idx);
    qsort(out, (size_t)n, sizeof *out, by_title);
    return n;
}
