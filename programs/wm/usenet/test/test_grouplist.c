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

static int keep(const glist_child_t *c, void *arg)
{
    glist_child_t **end = arg;
    *(*end)++ = *c;
    return 0;
}

static int stop(const glist_child_t *c, void *arg)
{
    (void)c;
    return ++*(int *)arg;
}

// The top level of `names`, filtered and ordered by the major value, as "a b c ".
static const char *order(const char *const *names, size_t n, const char *val, const char *filter,
                         size_t *nmajor)
{
    glist_t l = { 0 };
    for (size_t i = 0; i < n; i++)
        assert(glist_add(&l, names[i]) == 0);
    assert(glist_finish(&l) == 0);
    glist_child_t c[16], *end = c;
    glist_children(&l, "", 0, filter, keep, &end);
    static char major[GLIST_MAJOR_MAX][GLIST_NAME_MAX], out[512];
    int m = glist_parse_major(val, major, GLIST_MAJOR_MAX);
    *nmajor = glist_order_major(c, (size_t)(end - c), major, m);
    out[0] = '\0';
    for (glist_child_t *p = c; p < end; p++)
        sprintf(out + strlen(out), "%.*s ", (int)p->len, p->name);
    glist_free(&l);
    return out;
}

static void test_major(void)
{
    static char m[GLIST_MAJOR_MAX][GLIST_NAME_MAX];
    int n = glist_parse_major("comp humanities misc news rec sci soc talk alt", m, GLIST_MAJOR_MAX);
    assert(n == 9 && strcmp(m[0], "comp") == 0 && strcmp(m[8], "alt") == 0);
    n = glist_parse_major("  de,comp ,  rec, de ", m, GLIST_MAJOR_MAX);
    assert(n == 3 && strcmp(m[0], "de") == 0 && strcmp(m[1], "comp") == 0 && strcmp(m[2], "rec") == 0);
    assert(glist_parse_major("", m, GLIST_MAJOR_MAX) == 0);
    assert(glist_parse_major("  , ", m, GLIST_MAJOR_MAX) == 0);
    n = glist_parse_major("sci comp.lang a:b talk", m, GLIST_MAJOR_MAX);
    assert(n == 2 && strcmp(m[0], "sci") == 0 && strcmp(m[1], "talk") == 0);
    assert(glist_parse_major("a b c d e f g h i j k l m n o p q", m, GLIST_MAJOR_MAX) == 16);
    assert(strcmp(m[15], "p") == 0);

    static const char *in[] = { "alt.x", "aaa.x", "comp.x", "comp.lang", "de.x", "rec.x", "zz.lang" };
    size_t count = sizeof in / sizeof in[0], k;
    assert(strcmp(order(in, count, "comp rec alt", "", &k), "comp rec alt aaa de zz ") == 0 && k == 3);
    assert(strcmp(order(in, count, "sci rec", "", &k), "rec aaa alt comp de zz ") == 0 && k == 1);
    assert(strcmp(order(in, count, "", "", &k), "aaa alt comp de rec zz ") == 0 && k == 0);
    assert(strcmp(order(in, count, "zz rec de comp alt aaa", "", &k), "zz rec de comp alt aaa ") == 0 && k == 6);
    static const char *x[] = { "compx.a", "b.a" };
    assert(strcmp(order(x, 2, "comp", "", &k), "b compx ") == 0 && k == 0);
    assert(strcmp(order(in, count, "comp rec alt", "lang", &k), "comp zz ") == 0 && k == 1);
}

int main(void)
{
    test_major();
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
