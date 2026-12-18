// ftp: the interactive prompt (17.2b): BSD-style commands read from stdin, so a
// here-document scripts a session. The exit status is 1 if the last command failed.
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "ftp_cli.h"
#include "ftp_fmt.h"

#define MAX_WORDS 4

typedef struct {
    ftp_t *f;
    char host[256];
    int port;
    bool last_failed;
    bool quit;
} shell_t;

typedef struct {
    const char *name;
    int min_args, max_args;          // words after the command name
    int (*run)(shell_t *s, int argc, char **argv);   // 0 ok, 1 failed
    const char *usage, *help;
} command_t;

static const command_t commands[];

static void drop_session(shell_t *s)
{
    ftp_close(s->f);
    s->f = NULL;
}

// A failed library call: its message; a dead session is closed.
static int fail_with(shell_t *s, const char *what)
{
    int e = errno;
    cli_fail(s->f, what);
    if (e == ENOTCONN || e == ECONNRESET || e == ETIMEDOUT || e == EPROTO) {
        cli_err("connection lost; use open");
        drop_session(s);
    }
    return 1;
}

static int need_session(shell_t *s)
{
    if (s->f != NULL)
        return 0;
    cli_err("not connected");
    return -1;
}

static int login(shell_t *s, const char *user, const char *pass)
{
    drop_session(s);
    s->f = cli_open(s->host, s->port, user, pass);
    return s->f != NULL ? 0 : 1;
}

static int cmd_open(shell_t *s, int argc, char **argv)
{
    int port = FTP_PORT;
    if (argc == 2) {
        char *end;
        long v = strtol(argv[1], &end, 10);
        if (*end != '\0' || v < 1 || v > 65535) {
            cli_err("%s: bad port", argv[1]);
            return 1;
        }
        port = (int)v;
    }
    snprintf(s->host, sizeof s->host, "%s", argv[0]);
    s->port = port;
    return login(s, NULL, NULL);
}

static int cmd_user(shell_t *s, int argc, char **argv)
{
    if (s->host[0] == '\0') {
        cli_err("not connected");
        return 1;
    }
    return login(s, argv[0], argc == 2 ? argv[1] : NULL);
}

static int cmd_close(shell_t *s, int argc, char **argv)
{
    (void)argc; (void)argv;
    if (need_session(s) != 0)
        return 1;
    drop_session(s);
    return 0;
}

static int list_cmd(shell_t *s, int argc, char **argv, bool long_form)
{
    if (need_session(s) != 0)
        return 1;
    const char *path = argc == 1 ? argv[0] : NULL;
    if (cli_list(s->f, path, long_form) != 0)
        return fail_with(s, path);
    return 0;
}

static int cmd_ls(shell_t *s, int argc, char **argv) { return list_cmd(s, argc, argv, false); }
static int cmd_dir(shell_t *s, int argc, char **argv) { return list_cmd(s, argc, argv, true); }

static int cmd_cd(shell_t *s, int argc, char **argv)
{
    (void)argc;
    if (need_session(s) != 0)
        return 1;
    return ftp_cwd(s->f, argv[0]) == 0 ? 0 : fail_with(s, argv[0]);
}

static int cmd_pwd(shell_t *s, int argc, char **argv)
{
    (void)argc; (void)argv;
    if (need_session(s) != 0)
        return 1;
    char path[600];
    if (ftp_pwd(s->f, path, sizeof path) != 0)
        return fail_with(s, NULL);
    puts(path);
    return 0;
}

static int cmd_lcd(shell_t *s, int argc, char **argv)
{
    (void)s;
    const char *path = argc == 1 ? argv[0] : getenv("HOME");
    if (path == NULL)
        path = "/";
    if (chdir(path) != 0) {
        cli_err("%s: %s", path, strerror(errno));
        return 1;
    }
    return 0;
}

static int cmd_lpwd(shell_t *s, int argc, char **argv)
{
    (void)s; (void)argc; (void)argv;
    char path[PATH_MAX];
    if (getcwd(path, sizeof path) == NULL) {
        cli_err("lpwd: %s", strerror(errno));
        return 1;
    }
    puts(path);
    return 0;
}

static int cmd_get(shell_t *s, int argc, char **argv)
{
    if (need_session(s) != 0)
        return 1;
    const char *local = argc == 2 ? argv[1] : cli_base_name(argv[0]);
    if (local[0] == '\0') {
        cli_err("%s: no local name", argv[0]);
        return 1;
    }
    int r = cli_get(s->f, argv[0], local);
    return r == 0 ? 0 : r == -1 ? fail_with(s, argv[0]) : 1;
}

static int cmd_put(shell_t *s, int argc, char **argv)
{
    if (need_session(s) != 0)
        return 1;
    const char *remote = argc == 2 ? argv[1] : cli_base_name(argv[0]);
    if (remote[0] == '\0') {
        cli_err("%s: no remote name", argv[0]);
        return 1;
    }
    int r = cli_put(s->f, argv[0], remote);
    return r == 0 ? 0 : r == -1 ? fail_with(s, remote) : 1;
}

static int cmd_mkdir(shell_t *s, int argc, char **argv)
{
    (void)argc;
    if (need_session(s) != 0)
        return 1;
    return ftp_mkdir(s->f, argv[0]) == 0 ? 0 : fail_with(s, argv[0]);
}

static int cmd_rmdir(shell_t *s, int argc, char **argv)
{
    (void)argc;
    if (need_session(s) != 0)
        return 1;
    return ftp_rmdir(s->f, argv[0]) == 0 ? 0 : fail_with(s, argv[0]);
}

static int cmd_rm(shell_t *s, int argc, char **argv)
{
    (void)argc;
    if (need_session(s) != 0)
        return 1;
    return ftp_delete(s->f, argv[0]) == 0 ? 0 : fail_with(s, argv[0]);
}

static int cmd_rename(shell_t *s, int argc, char **argv)
{
    (void)argc;
    if (need_session(s) != 0)
        return 1;
    return ftp_rename(s->f, argv[0], argv[1]) == 0 ? 0 : fail_with(s, argv[0]);
}

static int cmd_size(shell_t *s, int argc, char **argv)
{
    (void)argc;
    if (need_session(s) != 0)
        return 1;
    int64_t n = ftp_size(s->f, argv[0]);
    if (n < 0)
        return fail_with(s, argv[0]);
    printf("%lld\n", (long long)n);
    return 0;
}

static int cmd_verbose(shell_t *s, int argc, char **argv)
{
    (void)argc; (void)argv;
    cli_verbose = !cli_verbose;
    if (s->f != NULL)
        ftp_set_trace(s->f, cli_verbose ? stderr : NULL);
    printf("verbose %s\n", cli_verbose ? "on" : "off");
    return 0;
}

static int cmd_help(shell_t *s, int argc, char **argv)
{
    (void)s; (void)argc; (void)argv;
    for (const command_t *c = commands; c->name != NULL; c++)
        printf("%-22s %s\n", c->usage, c->help);
    return 0;
}

static int cmd_quit(shell_t *s, int argc, char **argv)
{
    (void)argc; (void)argv;
    s->quit = true;
    return 0;
}

static const command_t commands[] = {
    { "open",    1, 2, cmd_open,    "open HOST [PORT]",  "connect and log in as anonymous" },
    { "user",    1, 2, cmd_user,    "user NAME [PASS]",  "log in again as NAME (asks for the password)" },
    { "close",   0, 0, cmd_close,   "close",             "end the session" },
    { "ls",      0, 1, cmd_ls,      "ls [PATH]",         "list names" },
    { "dir",     0, 1, cmd_dir,     "dir [PATH]",        "list with type, size and date" },
    { "cd",      1, 1, cmd_cd,      "cd PATH",           "change the remote folder" },
    { "pwd",     0, 0, cmd_pwd,     "pwd",               "print the remote folder" },
    { "lcd",     0, 1, cmd_lcd,     "lcd [PATH]",        "change the local folder (default $HOME)" },
    { "lpwd",    0, 0, cmd_lpwd,    "lpwd",              "print the local folder" },
    { "get",     1, 2, cmd_get,     "get REMOTE [LOCAL]", "download a file" },
    { "put",     1, 2, cmd_put,     "put LOCAL [REMOTE]", "upload a file" },
    { "mkdir",   1, 1, cmd_mkdir,   "mkdir PATH",        "make a remote folder" },
    { "rmdir",   1, 1, cmd_rmdir,   "rmdir PATH",        "remove a remote folder" },
    { "rm",      1, 1, cmd_rm,      "rm PATH",           "delete a remote file" },
    { "rename",  2, 2, cmd_rename,  "rename FROM TO",    "rename a remote file or folder" },
    { "size",    1, 1, cmd_size,    "size PATH",         "print a remote file's size" },
    { "verbose", 0, 0, cmd_verbose, "verbose",           "toggle the dialog trace on stderr" },
    { "help",    0, 0, cmd_help,    "help",              "this list" },
    { "quit",    0, 0, cmd_quit,    "quit",              "leave (also bye, end of input)" },
    { "bye",     0, 0, cmd_quit,    "bye",               "same as quit" },
    { NULL, 0, 0, NULL, NULL, NULL }
};

static int run_line(shell_t *s, char *line)
{
    char *w[MAX_WORDS + 1];
    int n = ftp_split_words(line, w, MAX_WORDS + 1);
    if (n < 0) {
        cli_err("bad quoting or too many words");
        return 1;
    }
    if (n == 0)
        return 0;
    for (const command_t *c = commands; c->name != NULL; c++) {
        if (strcmp(c->name, w[0]) != 0)
            continue;
        if (n - 1 < c->min_args || n - 1 > c->max_args) {
            fprintf(stderr, "usage: %s\n", c->usage);
            return 1;
        }
        return c->run(s, n - 1, w + 1);
    }
    cli_err("%s: unknown command (help lists them)", w[0]);
    return 1;
}

int ftp_shell(const char *host, int port)
{
    static shell_t s;
    bool tty = isatty(0);
    if (host != NULL) {
        char *a[2] = { (char *)host, NULL };
        char pbuf[16];
        if (port != FTP_PORT) {
            snprintf(pbuf, sizeof pbuf, "%d", port);
            a[1] = pbuf;
        }
        s.last_failed = cmd_open(&s, port != FTP_PORT ? 2 : 1, a) != 0;
    }
    char line[1024];
    while (!s.quit) {
        if (tty) {
            fputs("ftp> ", stdout);
            fflush(stdout);
        }
        if (fgets(line, sizeof line, stdin) == NULL)
            break;
        s.last_failed = run_line(&s, line) != 0;
        fflush(stdout);
    }
    drop_session(&s);
    return s.last_failed ? 1 : 0;
}
