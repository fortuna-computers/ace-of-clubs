// Host tests of grouplist: what is kept, the file, and the tree it makes.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "grouplist.h"

static int dump(const glist_child_t *c, void *arg)
{
    char *out = arg;
    sprintf(out + strlen(out), "%.*s%s/%zu ", (int)c->len, c->name, c->group ? "*" : "", c->below);
    return 0;
}

static const char *kids(const glist_t *l, const char *prefix, const char *filter)
{
    static char out[512];
    out[0] = '\0';
    glist_children(l, prefix, strlen(prefix), filter, dump, out);
    return out;
}

static int stop(const glist_child_t *c, void *arg)
{
    (void)c;
    return ++*(int *)arg;
}

int main(void)
{
    glist_t l = { 0 };
    static const char *in[] = { "comp.os.linux", "comp.lang-x", "comp.lang.c.moderated", "sci.math",
                                "comp.lang.c", "comp", "comp.lang.python", "Comp.Upper", "sci.math",
                                // none of these is kept
                                "", ".a", "a.", "a..b", "a b", "a:b", "a!b", "alt.binaries.x" };
    for (size_t i = 0; i < sizeof in / sizeof in[0]; i++)
        assert(glist_add(&l, in[i]) == 0);
    char big[GLIST_NAME_MAX + 1];
    memset(big, 'x', GLIST_NAME_MAX);
    big[GLIST_NAME_MAX] = '\0';
    assert(glist_add(&l, big) == 0);
    assert(glist_finish(&l) == 0);
    assert(l.n == 8);                   // the repeat is dropped

    assert(strcmp(kids(&l, "", ""), "Comp/1 comp*/5 sci/1 ") == 0);
    assert(strcmp(kids(&l, "comp", ""), "comp.lang/3 comp.lang-x*/0 comp.os/1 ") == 0);
    assert(strcmp(kids(&l, "comp.lang", ""), "comp.lang.c*/1 comp.lang.python*/0 ") == 0);
    assert(strcmp(kids(&l, "comp.lang.c", ""), "comp.lang.c.moderated*/0 ") == 0);
    assert(strcmp(kids(&l, "comp.lan", ""), "") == 0);
    assert(strcmp(kids(&l, "zz", ""), "") == 0);

    // The filter is a substring of the whole name, in any case; counts follow it.
    assert(strcmp(kids(&l, "", "LANG"), "comp/4 ") == 0);
    assert(strcmp(kids(&l, "comp", "python"), "comp.lang/1 ") == 0);
    assert(strcmp(kids(&l, "", "nothing"), "") == 0);
    assert(glist_count(&l, "") == 8 && glist_count(&l, "math") == 1 && glist_count(&l, "comp.") == 6);

    int seen = 0;
    assert(glist_children(&l, "", 0, "", stop, &seen) == 1 && seen == 1);

    char path[] = "/tmp/test_grouplist_XXXXXX";
    int fd = mkstemp(path);
    assert(fd >= 0);
    close(fd);
    glist_t back;
    assert(glist_load(&back, path) == -1 && errno == EINVAL);     // an empty file
    snprintf(l.server, sizeof l.server, "news.example:563");
    assert(glist_save(&l, path) == 0);
    assert(glist_load(&back, path) == 0);
    assert(strcmp(back.server, "news.example:563") == 0 && back.n == l.n);
    for (size_t i = 0; i < l.n; i++)
        assert(strcmp(back.names[i], l.names[i]) == 0);
    glist_free(&back);

    // A file out of order, with a bad line and no last newline, is put right.
    FILE *f = fopen(path, "w");
    assert(f != NULL && fputs("# h:1\nb.x\n\nbad name\na.y", f) >= 0 && fclose(f) == 0);
    assert(glist_load(&back, path) == 0);
    assert(back.n == 2 && strcmp(back.names[0], "a.y") == 0 && strcmp(back.names[1], "b.x") == 0);
    glist_free(&back);

    f = fopen(path, "w");
    assert(f != NULL && fputs("a.y\n", f) >= 0 && fclose(f) == 0);
    assert(glist_load(&back, path) == -1 && errno == EINVAL && back.n == 0);
    unlink(path);
    assert(glist_load(&back, path) == -1 && errno == ENOENT);

    // An empty list saves and loads.
    glist_t empty = { 0 };
    assert(glist_finish(&empty) == 0 && glist_save(&empty, path) == 0);
    assert(glist_load(&back, path) == 0 && back.n == 0 && strcmp(kids(&back, "", ""), "") == 0);
    glist_free(&back);
    glist_free(&empty);
    glist_free(&l);
    unlink(path);
    puts("test_grouplist: ok");
    return 0;
}
