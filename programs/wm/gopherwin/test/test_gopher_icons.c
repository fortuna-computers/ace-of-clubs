// Host tests for the gopher type icons (programs/wm/gopherwin/gopher_icons.c, 17.1h2).
#include <stdio.h>
#include <string.h>

#include "gopher_icons.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

int main(void)
{
    // Every type letter of the SDK's table, the one only gopherwin knows (p) and an unknown one.
    const char *types = "10 7h3 95dgIs8T2pZ\x01";
    for (const char *t = types; *t != '\0'; t++) {
        const char *name = gicon_name(*t);
        size_t n = 0;
        const unsigned char *f = gicon_fvb(name, &n);
        if (f == NULL) {
            fprintf(stderr, "type 0x%02x: icon \"%s\" has no image (bad art row or character?)\n", *t, name);
            failures++;
            continue;
        }
        CHECK(n == 81);
        CHECK(f[0] == 'F' && f[1] == 'B' && f[2] == 1);
        CHECK(f[3] == 12 && f[4] == 0 && f[5] == 12 && f[6] == 0);
        CHECK((f[7] < 16 || f[7] == 255) && f[8] == 0);   // a free index (255: no transparent pixel), uncompressed
    }
    CHECK(strcmp(gicon_name('Z'), "unknown") == 0);
    CHECK(strcmp(gicon_name('1'), "dir") == 0);
    CHECK(gicon_fvb("nope", NULL) == NULL);
    CHECK(gicon_fvb("", NULL) == NULL);
    // The same image on a second ask.
    CHECK(gicon_fvb("dir", NULL) == gicon_fvb("dir", NULL));
    if (failures)
        fprintf(stderr, "%d failures\n", failures);
    else
        puts("test_gopher_icons: ok");
    return failures != 0;
}
