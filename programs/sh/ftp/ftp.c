// ftp: command-line FTP client (17.2b). One-shot (a URL: download, list, upload) and, with a
// host or no argument, the interactive prompt (ftp_shell.c). The protocol is the SDK FTP
// library's (sdk/ftp/); this file does the arguments and the one-shot forms.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "ftp_cli.h"

#define USAGE \
    "usage: ftp [-qv] URL [FILE]       download a file (FILE \"-\": stdout) or list a folder\n" \
    "       ftp [-qv] -l URL           list a folder in long form\n" \
    "       ftp [-qv] -u FILE URL      upload FILE (a URL ending in / keeps its name)\n" \
    "       ftp [-v] [HOST [PORT]]     interactive\n"

static int usage(void)
{
    fputs(USAGE, stderr);
    return 2;
}

static bool is_ftp_url(const char *s)
{
    return strncasecmp(s, "ftp://", 6) == 0;
}

// Connects as the URL says. NULL (message printed) on failure.
static ftp_t *open_url(const ftp_url_t *u)
{
    return cli_open(u->host, u->port, u->user[0] ? u->user : NULL, u->pass[0] ? u->pass : NULL);
}

static int do_download(const ftp_url_t *u, const char *file, bool long_form)
{
    ftp_t *f = open_url(u);
    if (f == NULL)
        return 1;
    int rc = 1;
    if (u->dir) {
        if (cli_list(f, u->path, long_form) == 0)
            rc = 0;
        else
            cli_fail(f, u->path);
    } else {
        const char *local = file != NULL ? file : cli_base_name(u->path);
        int r = cli_get(f, u->path, local);
        if (r == 0) {
            rc = 0;
        } else if (r == -1 && errno == ENOENT && file == NULL && ftp_cwd(f, u->path) == 0) {
            // a folder given without its slash
            if (cli_list(f, u->path, long_form) == 0)
                rc = 0;
            else
                cli_fail(f, u->path);
        } else if (r == -1) {
            cli_fail(f, u->path);
        }
    }
    ftp_close(f);
    return rc;
}

static int do_upload(const ftp_url_t *u, const char *file)
{
    char remote[600];
    if (u->dir) {
        const char *base = cli_base_name(file);
        if (base[0] == '\0' || snprintf(remote, sizeof remote, "%s%s", u->path, base) >= (int)sizeof remote) {
            cli_err("%s: no usable file name", file);
            return 1;
        }
    } else {
        snprintf(remote, sizeof remote, "%s", u->path);
    }
    ftp_t *f = open_url(u);
    if (f == NULL)
        return 1;
    int r = cli_put(f, file, remote);
    if (r == -1)
        cli_fail(f, remote);
    ftp_close(f);
    return r == 0 ? 0 : 1;
}

int main(int argc, char **argv)
{
    bool long_form = false;
    const char *upload = NULL;
    int i = 1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1] != '\0'; i++) {
        for (const char *p = argv[i] + 1; *p; p++) {
            if (*p == 'q') cli_quiet = true;
            else if (*p == 'v') cli_verbose = true;
            else if (*p == 'l') long_form = true;
            else if (*p == 'u' && p[1] == '\0' && i + 1 < argc) upload = argv[++i];
            else return usage();
        }
    }
    int rest = argc - i;

    if (upload != NULL || long_form || (rest >= 1 && is_ftp_url(argv[i]))) {
        if (rest < 1 || (upload != NULL && (rest != 1 || long_form)) || rest > 2 || (long_form && rest != 1))
            return usage();
        ftp_url_t u;
        if (ftp_url_parse(argv[i], &u) != 0) {
            cli_err("%s: not a valid ftp:// URL", argv[i]);
            return 1;
        }
        return upload != NULL ? do_upload(&u, upload)
                              : do_download(&u, rest == 2 ? argv[i + 1] : NULL, long_form);
    }

    if (rest > 2)
        return usage();
    int port = FTP_PORT;
    if (rest == 2) {
        char *end;
        long v = strtol(argv[i + 1], &end, 10);
        if (*end != '\0' || v < 1 || v > 65535)
            return usage();
        port = (int)v;
    }
    return ftp_shell(rest >= 1 ? argv[i] : NULL, port);
}
