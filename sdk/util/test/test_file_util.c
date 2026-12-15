#include "file_util.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failed++; } } while (0)

static void put(const char *path, const char *data, size_t n)
{
    FILE *f = fopen(path, "wb");
    fwrite(data, 1, n, f);
    fclose(f);
}

int main(void)
{
    char dir[] = "/tmp/test_file_util_XXXXXX";
    if (mkdtemp(dir) == NULL)
        return 1;
    char p[128], q[128];
    snprintf(p, sizeof p, "%s/f", dir);
    snprintf(q, sizeof q, "%s/empty", dir);
    put(p, "hello\n", 6);
    put(q, "", 0);

    size_t len = 99;
    char *b = file_read_all(p, 0, &len);
    CHECK(b != NULL && len == 6 && memcmp(b, "hello\n", 7) == 0);   // with the NUL
    free(b);
    b = file_read_all(p, 6, &len);
    CHECK(b != NULL && len == 6);
    free(b);
    errno = 0;
    CHECK(file_read_all(p, 5, &len) == NULL && errno == EFBIG);
    b = file_read_all(p, 0, NULL);
    CHECK(b != NULL && strcmp(b, "hello\n") == 0);
    free(b);
    len = 99;
    b = file_read_all(q, 0, &len);
    CHECK(b != NULL && len == 0 && b[0] == '\0');
    free(b);
    errno = 0;
    CHECK(file_read_all(dir, 0, &len) == NULL && errno == EISDIR);
    snprintf(q, sizeof q, "%s/missing", dir);
    errno = 0;
    CHECK(file_read_all(q, 0, &len) == NULL && errno == ENOENT);

    unlink(p);
    snprintf(p, sizeof p, "%s/empty", dir);
    unlink(p);
    rmdir(dir);
    printf(failed ? "%d FAILED\n" : "all passed\n", failed);
    return failed != 0;
}
