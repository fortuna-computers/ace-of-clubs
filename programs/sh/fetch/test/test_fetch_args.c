// Host test for fetch_args.c.
#include <stdio.h>
#include <string.h>

#include "fetch_args.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

#define PARSE(a, ...) ({ char *v[] = { "fetch", __VA_ARGS__ }; fetch_parse_args((int)(sizeof v / sizeof *v), v, &(a)); })

int main(void)
{
    fetch_args_t a;
    CHECK(PARSE(a, "http://h/") == 0 && strcmp(a.url, "http://h/") == 0 && !a.fail && a.out_file == NULL);
    CHECK(PARSE(a, "-f", "-i", "-I", "-s", "-v", "-L", "u") == 0 && a.fail && a.include && a.head && a.silent &&
          a.verbose && a.follow);
    CHECK(PARSE(a, "-sL", "u") == 0 && a.silent && a.follow);
    CHECK(PARSE(a, "-sLo", "f", "u") == 0 && a.silent && a.follow && strcmp(a.out_file, "f") == 0);
    CHECK(PARSE(a, "-o", "file", "u") == 0 && strcmp(a.out_file, "file") == 0);
    CHECK(PARSE(a, "-ofile", "u") == 0 && strcmp(a.out_file, "file") == 0);
    CHECK(PARSE(a, "-O", "u") == 0 && a.remote_name);
    CHECK(PARSE(a, "-X", "PUT", "u") == 0 && strcmp(a.method, "PUT") == 0);
    CHECK(PARSE(a, "-XDELETE", "u") == 0 && strcmp(a.method, "DELETE") == 0);
    CHECK(PARSE(a, "-H", "A: 1", "-H", "B:", "-HC: 3", "u") == 0 && a.nheaders == 3 &&
          strcmp(a.headers[0], "A: 1") == 0 && strcmp(a.headers[1], "B:") == 0 && strcmp(a.headers[2], "C: 3") == 0);
    CHECK(PARSE(a, "-d", "a=1", "-d", "b=2", "-d@file", "-d", "@-", "u") == 0 && a.ndata == 4 &&
          strcmp(a.data[0], "a=1") == 0 && strcmp(a.data[2], "@file") == 0 && strcmp(a.data[3], "@-") == 0);
    CHECK(PARSE(a, "u", "-s") == 0 && a.silent && strcmp(a.url, "u") == 0);     // options after the URL
    CHECK(PARSE(a, "--", "-weird") == 0 && strcmp(a.url, "-weird") == 0);
    CHECK(PARSE(a, "-I", "-o", "f", "u") == 0 && a.head);
    CHECK(PARSE(a, "-k", "u") == 0 && a.insecure && a.cacert == NULL);
    CHECK(PARSE(a, "-sk", "u") == 0 && a.insecure && a.silent);
    CHECK(PARSE(a, "--cacert", "ca.pem", "u") == 0 && strcmp(a.cacert, "ca.pem") == 0 && !a.insecure);
    CHECK(PARSE(a, "--cacert=ca.pem", "u") == 0 && strcmp(a.cacert, "ca.pem") == 0);
    CHECK(PARSE(a, "u", "--cacert", "/sd/ca.pem") == 0 && strcmp(a.cacert, "/sd/ca.pem") == 0 &&
          strcmp(a.url, "u") == 0);

    // usage errors
    CHECK(PARSE(a, "-z", "u") == -1);
    CHECK(PARSE(a, "--help", "u") == -1);
    CHECK(PARSE(a, "u", "--cacert") == -1);                                         // no FILE
    CHECK(PARSE(a, "--cacert=", "u") == -1);
    CHECK(PARSE(a, "--bogus", "u") == -1);
    CHECK(PARSE(a, "--cacertx", "f", "u") == -1);
    CHECK(PARSE(a, "-o") == -1);
    CHECK(PARSE(a, "u", "-d") == -1);
    CHECK(PARSE(a, "-X") == -1);
    CHECK(PARSE(a, "-H") == -1);
    CHECK(PARSE(a, "-X", "", "u") == -1);
    CHECK(({ char *v[] = { "fetch" }; fetch_parse_args(1, v, &a); }) == -1);        // no URL
    CHECK(PARSE(a, "-s") == -1);
    CHECK(PARSE(a, "u", "v") == -1);                                                 // two URLs
    CHECK(PARSE(a, "-o", "a", "-O", "u") == -1);
    CHECK(PARSE(a, "-I", "-d", "x", "u") == -1);
    CHECK(PARSE(a, "-H", "NoColon", "u") == -1);
    CHECK(PARSE(a, "-H", "A: b\r\nC: d", "u") == -1);
    {
        char *v[80] = { "fetch" };
        int n = 1;
        for (int i = 0; i < FETCH_MAX_HEADERS + 1; i++) {
            v[n++] = "-H";
            v[n++] = "A: b";
        }
        v[n++] = "u";
        CHECK(fetch_parse_args(n, v, &a) == -1);
    }

    printf("test_fetch_args: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
