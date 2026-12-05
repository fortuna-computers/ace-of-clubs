// Host unit tests for the sbase port's getline/getdelim/strndup. Run with `make test` in src/.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

int main(void)
{
    test_strndup();
    test_getline();
    test_getline_long_line_and_reused_buffer();
    test_getdelim();
    puts("test_compat: ok");
    return 0;
}
