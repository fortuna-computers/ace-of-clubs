// Host test for the ssh program's pure parts (task 8.12c): the command line
// (ssh_args.c) and the "~" escapes (ssh_escape.c).
#include <stdio.h>
#include <string.h>

#include "ssh_args.h"
#include "ssh_escape.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static int parse(const char *conf, ssh_args_t *a, char *err, int argc, ...)
{
    char *argv[16] = { "ssh" };
    __builtin_va_list ap;
    __builtin_va_start(ap, argc);
    for (int i = 1; i < argc; i++)
        argv[i] = __builtin_va_arg(ap, char *);
    __builtin_va_end(ap);
    return ssh_args_parse(argc, argv, conf, a, err, 256);
}

static void test_args(void)
{
    ssh_args_t a;
    char err[256];
    CHECK(parse("", &a, err, 2, "h") != 0 && strstr(err, "no user name"));
    CHECK(parse("cfg", &a, err, 2, "h") == 0 && !strcmp(a.user, "cfg") && !strcmp(a.host, "h") && a.port == 22 && !a.has_command);
    CHECK(parse("cfg", &a, err, 2, "u@h") == 0 && !strcmp(a.user, "u") && !strcmp(a.host, "h"));
    CHECK(parse("", &a, err, 2, "a@b@h") == 0 && !strcmp(a.user, "a@b") && !strcmp(a.host, "h"));
    CHECK(parse("cfg", &a, err, 4, "-l", "opt", "h") == 0 && !strcmp(a.user, "opt"));
    CHECK(parse("cfg", &a, err, 4, "-l", "opt", "u@h") == 0 && !strcmp(a.user, "u"));
    CHECK(parse("", &a, err, 4, "-p", "2222", "u@h") == 0 && a.port == 2222);
    CHECK(parse("", &a, err, 4, "-p", "0", "u@h") != 0 && strstr(err, "bad port"));
    CHECK(parse("", &a, err, 4, "-p", "70000", "u@h") != 0 && strstr(err, "bad port"));
    CHECK(parse("", &a, err, 4, "-p", "x", "u@h") != 0 && strstr(err, "bad port"));
    CHECK(parse("", &a, err, 1) != 0 && strstr(err, "usage:"));
    CHECK(parse("", &a, err, 2, "-p") != 0 && strstr(err, "usage:"));
    CHECK(parse("", &a, err, 3, "-x", "h") != 0 && strstr(err, "usage:"));
    CHECK(parse("", &a, err, 2, "u@") != 0 && strstr(err, "usage:"));
    CHECK(parse("c", &a, err, 5, "h", "ls", "-l", "/sd") == 0 && a.has_command && !strcmp(a.command, "ls -l /sd"));
    CHECK(parse("c", &a, err, 4, "--", "h", "-l") == 0 && !strcmp(a.host, "h") && !strcmp(a.command, "-l"));
    CHECK(parse("c", &a, err, 4, "h", "-p", "1") == 0 && a.port == 22 && !strcmp(a.command, "-p 1"));
    CHECK(parse(NULL, &a, err, 2, "h") != 0);
    char big[1100];
    memset(big, 'x', sizeof big - 1);
    big[sizeof big - 1] = '\0';
    CHECK(parse("c", &a, err, 3, "h", big) != 0 && strstr(err, "too long"));
}

static size_t filter(ssh_esc_t *e, const char *in, char *out, int *act)
{
    uint8_t o[64];
    size_t n = ssh_esc_filter(e, (const uint8_t *)in, strlen(in), o, act);
    memcpy(out, o, n);
    out[n] = '\0';
    return n;
}

static void test_escape(void)
{
    ssh_esc_t e;
    char out[64];
    int act;
    ssh_esc_init(&e);
    filter(&e, "ab", out, &act);
    CHECK(!strcmp(out, "ab") && act == 0);
    filter(&e, "~.", out, &act);                      // mid-line: plain text
    CHECK(!strcmp(out, "~.") && act == 0);
    ssh_esc_init(&e);
    filter(&e, "~.", out, &act);                      // at the start
    CHECK(act == SSH_ESC_DISCONNECT && out[0] == '\0');
    ssh_esc_init(&e);
    filter(&e, "x\r~.", out, &act);                   // after CR
    CHECK(act == SSH_ESC_DISCONNECT && !strcmp(out, "x\r"));
    ssh_esc_init(&e);
    filter(&e, "x\n~.", out, &act);                   // after LF
    CHECK(act == SSH_ESC_DISCONNECT && !strcmp(out, "x\n"));
    ssh_esc_init(&e);
    filter(&e, "~~", out, &act);
    CHECK(!strcmp(out, "~") && act == 0);
    filter(&e, "~.", out, &act);                      // "~~" put us mid-line
    CHECK(!strcmp(out, "~.") && act == 0);
    ssh_esc_init(&e);
    filter(&e, "~?z", out, &act);
    CHECK(act == SSH_ESC_HELP && !strcmp(out, "z"));
    ssh_esc_init(&e);
    filter(&e, "~x", out, &act);
    CHECK(!strcmp(out, "~x") && act == 0);
    ssh_esc_init(&e);
    filter(&e, "~\r~.", out, &act);                   // "~" then Enter: both sent, new line
    CHECK(act == SSH_ESC_DISCONNECT && !strcmp(out, "~\r"));
    ssh_esc_init(&e);
    size_t n = filter(&e, "~", out, &act);            // "~" at the end of a read
    CHECK(n == 0 && act == 0);
    filter(&e, ".", out, &act);
    CHECK(act == SSH_ESC_DISCONNECT);
    ssh_esc_init(&e);
    filter(&e, "~", out, &act);
    n = filter(&e, "q", out, &act);
    CHECK(n == 2 && !strcmp(out, "~q"));
}

int main(void)
{
    test_args();
    test_escape();
    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
