// Host test of weather_places: the list file and its operations.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "weather_places.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static wx_place mk(const char *name, double lat, double lon)
{
    wx_place p = {0};
    snprintf(p.name, sizeof p.name, "%s", name);
    p.lat = lat;
    p.lon = lon;
    snprintf(p.tz, sizeof p.tz, "Europe/Lisbon");
    return p;
}

static void test_ops(void)
{
    wx_places l = {0};
    wx_place a = mk("A", 1, 2), b = mk("B", 3, 4), c = mk("C", 5, 6);
    CHECK(wx_places_add(&l, &a) == 0 && wx_places_add(&l, &b) == 0 && wx_places_add(&l, &c) == 0);
    CHECK(wx_places_set_home(&l, 2) == 0);
    CHECK(strcmp(l.v[0].name, "C") == 0 && strcmp(l.v[1].name, "A") == 0 && strcmp(l.v[2].name, "B") == 0);
    wx_place dup = mk("Other", 3.00004, 4);
    CHECK(wx_places_add(&l, &dup) == -1 && errno == EEXIST);
    wx_place tab = mk("a\tb", 9, 9);
    CHECK(wx_places_add(&l, &tab) == -1 && errno == EINVAL);
    CHECK(wx_places_remove(&l, 5) == -1 && errno == EINVAL);
    CHECK(wx_places_remove(&l, 0) == 0 && l.n == 2 && strcmp(l.v[0].name, "A") == 0);
    CHECK(wx_places_set_home(&l, 7) == -1);
    for (int i = l.n; i < WX_PLACES_MAX; i++) {
        wx_place p = mk("X", 10 + i, 20);
        CHECK(wx_places_add(&l, &p) == 0);
    }
    wx_place extra = mk("Extra", -50, -50);
    CHECK(wx_places_add(&l, &extra) == -1 && errno == ENOSPC);
}

static void test_file(void)
{
    char path[] = "/tmp/wxplacesXXXXXX";
    int fd = mkstemp(path);
    close(fd);
    wx_places l = {0}, r;
    wx_place a = mk("Porto, Portugal", 41.1485, -8.61097), b = mk("São Paulo, Brazil", -23.5505, -46.6333);
    wx_place c = mk("C", 0, 0);
    wx_places_add(&l, &a);
    wx_places_add(&l, &b);
    wx_places_add(&l, &c);
    CHECK(wx_places_save(&l, path) == 0);
    char tmp[600];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    CHECK(access(tmp, F_OK) != 0);
    CHECK(wx_places_load(&r, path) == 0 && r.n == 3);
    CHECK(strcmp(r.v[1].name, "São Paulo, Brazil") == 0 && r.v[1].lat < -23.55 && r.v[1].lat > -23.5506);
    CHECK(strcmp(r.v[0].tz, "Europe/Lisbon") == 0);

    FILE *f = fopen(path, "w");
    fputs("Good\t1.0\t2.0\tUTC\n"
          "Three\t1.0\t2.0\n"
          "Far\t91\t2.0\tUTC\n"
          "\t1.0\t2.0\tUTC\n"
          "Lon\t1\t181\tUTC\n"
          "Also good\t-3\t-4\tUTC\n", f);
    fclose(f);
    CHECK(wx_places_load(&r, path) == 0 && r.n == 2);
    CHECK(strcmp(r.v[0].name, "Good") == 0 && strcmp(r.v[1].name, "Also good") == 0);

    f = fopen(path, "w");
    for (int i = 0; i < 22; i++)
        fprintf(f, "P%d\t%d\t1\tUTC\n", i, i);
    fclose(f);
    CHECK(wx_places_load(&r, path) == 0 && r.n == 20);
    remove(path);
    CHECK(wx_places_load(&r, path) == 0 && r.n == 0);       // missing file
}

int main(void)
{
    test_ops();
    test_file();
    if (fails == 0)
        printf("test_weather_places: all passed\n");
    return fails != 0;
}
