#include "weather_places.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char *wx_places_path(void)
{
    const char *home = getenv("HOME");
    if (home == NULL || home[0] == '\0')
        return NULL;
    size_t n = strlen(home) + sizeof "/.weather-places";
    char *s = malloc(n);
    if (s != NULL)
        snprintf(s, n, "%s/.weather-places", home);
    return s;
}

// Parses one line (without its newline) into pl; NULL, or the reason it is bad.
static const char *parse_line(char *line, wx_place *pl)
{
    char *f[4];
    int nf = 0;
    for (char *s = line; nf < 5; ) {
        if (nf < 4)
            f[nf] = s;
        nf++;
        char *tab = strchr(s, '\t');
        if (tab == NULL)
            break;
        *tab = '\0';
        s = tab + 1;
    }
    if (nf != 4)
        return "need 4 tab-separated fields";
    if (f[0][0] == '\0')
        return "empty name";
    char *end;
    double lat = strtod(f[1], &end);
    if (end == f[1] || *end != '\0' || !(lat >= -90 && lat <= 90))
        return "latitude outside -90..90";
    double lon = strtod(f[2], &end);
    if (end == f[2] || *end != '\0' || !(lon >= -180 && lon <= 180))
        return "longitude outside -180..180";
    memset(pl, 0, sizeof *pl);
    snprintf(pl->name, sizeof pl->name, "%s", f[0]);
    pl->lat = lat;
    pl->lon = lon;
    snprintf(pl->tz, sizeof pl->tz, "%s", f[3]);
    return NULL;
}

int wx_places_load(wx_places *p, const char *path)
{
    memset(p, 0, sizeof *p);
    FILE *f = fopen(path, "r");
    if (f == NULL)
        return errno == ENOENT ? 0 : -1;
    char line[256];
    for (int ln = 1; fgets(line, sizeof line, f) != NULL; ln++) {
        size_t n = strlen(line);
        if (n > 0 && line[n - 1] == '\n')
            line[--n] = '\0';
        else if (n == sizeof line - 1) {           // too long: skip the rest of it
            int c;
            while ((c = fgetc(f)) != EOF && c != '\n')
                ;
            fprintf(stderr, "weather: ~/.weather-places line %d: line too long\n", ln);
            continue;
        }
        if (n == 0)
            continue;
        wx_place pl;
        const char *why = parse_line(line, &pl);
        if (why == NULL && p->n >= WX_PLACES_MAX)
            why = "more than 20 places";
        if (why != NULL) {
            fprintf(stderr, "weather: ~/.weather-places line %d: %s\n", ln, why);
            continue;
        }
        p->v[p->n++] = pl;
    }
    fclose(f);
    return 0;
}

int wx_places_save(const wx_places *p, const char *path)
{
    char tmp[512];
    if (snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp) {
        errno = ENAMETOOLONG;
        return -1;
    }
    FILE *f = fopen(tmp, "w");
    if (f == NULL)
        return -1;
    for (int i = 0; i < p->n; i++)
        fprintf(f, "%s\t%.4f\t%.4f\t%s\n", p->v[i].name, p->v[i].lat, p->v[i].lon, p->v[i].tz);
    int bad = ferror(f) != 0;
    if (fclose(f) != 0)
        bad = 1;
    if (bad || rename(tmp, path) != 0) {
        int e = errno;
        remove(tmp);
        errno = e != 0 ? e : EIO;
        return -1;
    }
    return 0;
}

int wx_places_add(wx_places *p, const wx_place *pl)
{
    if (pl->name[0] == '\0' || strpbrk(pl->name, "\t\n") != NULL || strpbrk(pl->tz, "\t\n") != NULL) {
        errno = EINVAL;
        return -1;
    }
    for (int i = 0; i < p->n; i++)
        if (fabs(p->v[i].lat - pl->lat) < 0.0001 && fabs(p->v[i].lon - pl->lon) < 0.0001) {
            errno = EEXIST;
            return -1;
        }
    if (p->n >= WX_PLACES_MAX) {
        errno = ENOSPC;
        return -1;
    }
    p->v[p->n++] = *pl;
    return 0;
}

int wx_places_remove(wx_places *p, int i)
{
    if (i < 0 || i >= p->n) {
        errno = EINVAL;
        return -1;
    }
    memmove(&p->v[i], &p->v[i + 1], (size_t)(p->n - i - 1) * sizeof p->v[0]);
    p->n--;
    return 0;
}

int wx_places_set_home(wx_places *p, int i)
{
    if (i < 0 || i >= p->n) {
        errno = EINVAL;
        return -1;
    }
    wx_place home = p->v[i];
    memmove(&p->v[1], &p->v[0], (size_t)i * sizeof p->v[0]);
    p->v[0] = home;
    return 0;
}
