// Host unit tests for the sbase port's getline/getdelim/strndup. Run with `make test` in kernel/.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "ace_compat.h"

static FILE *text(const char *s)
{
    FILE *fp = fmemopen((void *)s, strlen(s), "r");
    assert(fp != NULL);
    return fp;
}

static void test_strndup(void)
{
    char *p = strndup("hello", 3);
    assert(strcmp(p, "hel") == 0);
    free(p);
    p = strndup("hi", 10);   // shorter than the limit: copies only the string
    assert(strcmp(p, "hi") == 0);
    free(p);
    p = strndup("abc", 0);
    assert(strcmp(p, "") == 0);
    free(p);
}

static void test_getline(void)
{
    FILE *fp = text("one\ntwo\n\nlast");
    char *line = NULL;
    size_t size = 0;
    assert(getline(&line, &size, fp) == 4 && strcmp(line, "one\n") == 0);
    assert(getline(&line, &size, fp) == 4 && strcmp(line, "two\n") == 0);
    assert(getline(&line, &size, fp) == 1 && strcmp(line, "\n") == 0);
    assert(getline(&line, &size, fp) == 4 && strcmp(line, "last") == 0);   // no final newline
    assert(getline(&line, &size, fp) == -1);                               // end of file
    free(line);
    fclose(fp);
}

static void test_getline_long_line_and_reused_buffer(void)
{
    char big[1001];
    memset(big, 'x', 1000);
    big[1000] = '\0';
    char input[1010];
    snprintf(input, sizeof input, "%s\nab\n", big);
    FILE *fp = text(input);
    char *line = malloc(4);   // too small, and not from getline: must grow
    size_t size = 4;
    assert(getline(&line, &size, fp) == 1001);
    assert(strlen(line) == 1001 && size >= 1002);
    assert(getline(&line, &size, fp) == 3 && strcmp(line, "ab\n") == 0);   // shorter line reuses the buffer
    free(line);
    fclose(fp);
}

static void test_getdelim(void)
{
    FILE *fp = text("a,b,,c");
    char *line = NULL;
    size_t size = 0;
    assert(getdelim(&line, &size, ',', fp) == 2 && strcmp(line, "a,") == 0);
    assert(getdelim(&line, &size, ',', fp) == 2 && strcmp(line, "b,") == 0);
    assert(getdelim(&line, &size, ',', fp) == 1 && strcmp(line, ",") == 0);
    assert(getdelim(&line, &size, ',', fp) == 1 && strcmp(line, "c") == 0);
    assert(getdelim(&line, &size, ',', fp) == -1);
    free(line);
    fclose(fp);
}

static void check_parts(const char *path, const char *base, const char *dir)
{
    char a[64], b[64];
    strcpy(a, path);
    strcpy(b, path);
    assert(strcmp(basename(a), base) == 0);
    assert(strcmp(dirname(b), dir) == 0);
}

static void test_basename_dirname(void)
{
    check_parts("/sd/a/b.txt", "b.txt", "/sd/a");
    check_parts("/sd/a/", "a", "/sd");
    check_parts("a//b//", "b", "a");
    check_parts("file", "file", ".");
    check_parts("/file", "file", "/");
    check_parts("/", "/", "/");
    check_parts("///", "/", "/");
    check_parts("", ".", ".");
    assert(strcmp(basename(NULL), ".") == 0);
    assert(strcmp(dirname(NULL), ".") == 0);
}

static int compare_ints(const void *a, const void *b)
{
    return *(const int *)a - *(const int *)b;
}

static void test_tsearch(void)
{
    static int keys[] = { 5, 2, 8, 2, 9, 5 };
    void *root = NULL;
    int added = 0;
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++) {
        const int **node = tsearch(&keys[i], &root, compare_ints);
        assert(node != NULL && **node == keys[i]);
        if (*node == &keys[i])
            added++;                                // a new key: stored as given
    }
    assert(added == 4);                             // 2 and 5 were found again
    int probe = 8;
    const int **node = tsearch(&probe, &root, compare_ints);
    assert(*node == &keys[2]);                      // the stored key, not the probe
    assert(tsearch(&probe, NULL, compare_ints) == NULL);
}

static void test_strptime(void)
{
    struct tm t = { 0 };
    const char *end = strptime("202001021530.45", "%Y%m%d%H%M.%S", &t);
    assert(end != NULL && *end == '\0');
    assert(t.tm_year == 120 && t.tm_mon == 0 && t.tm_mday == 2);
    assert(t.tm_hour == 15 && t.tm_min == 30 && t.tm_sec == 45);
    assert(strptime("6901021530", "%y%m%d%H%M", &t) != NULL && t.tm_year == 69);
    assert(strptime("6801021530", "%y%m%d%H%M", &t) != NULL && t.tm_year == 168);
    assert(strptime("2021-03-04T05:06:07", "%Y-%m-%dT%H:%M:%S", &t) != NULL);
    assert(t.tm_year == 121 && t.tm_mon == 2 && t.tm_mday == 4 && t.tm_sec == 7);
    assert(strptime("2021-3-4", "%Y-%m-%d", &t) != NULL && t.tm_mday == 4);   // short fields
    assert(strptime("20201302", "%Y%m%d", &t) == NULL);                        // month 13
    assert(strptime("2020-01", "%Y/%m", &t) == NULL);                          // literal differs
    assert(strptime("2020", "%Y%m", &t) == NULL);                              // field missing
    assert(strptime("12", "%j", &t) == NULL);                                  // unknown field
    end = strptime("10:20 rest", "%H:%M", &t);
    assert(end != NULL && strcmp(end, " rest") == 0);                          // where it stopped
}

int main(void)
{
    test_strptime();
    test_tsearch();
    test_strndup();
    test_getline();
    test_getline_long_line_and_reused_buffer();
    test_getdelim();
    test_basename_dirname();
    puts("test_compat: ok");
    return 0;
}
