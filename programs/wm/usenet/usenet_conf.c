// usenet_conf: see usenet_conf.h.
#include "usenet_conf.h"

#include <ace/config.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "mail_conf.h"

#define PAGE_DEFAULT 200

void usenet_conf_load(usenet_conf_t *c)
{
    memset(c, 0, sizeof *c);
    ace_config_get("usenet", "server", USENET_DEFAULT_SERVER, c->server, sizeof c->server);
    ace_config_get("usenet", "user", "", c->user, sizeof c->user);
    ace_config_get("usenet", "name", "", c->name, sizeof c->name);
    ace_config_get("usenet", "email", "", c->email, sizeof c->email);
    ace_config_get("usenet", "major", USENET_DEFAULT_MAJOR, c->major, sizeof c->major);
    char val[32];
    ace_config_get("usenet", "page", "200", val, sizeof val);
    char *end;
    long v = strtol(val, &end, 10);
    if (end == val || *end != '\0' || v < USENET_PAGE_MIN || v > USENET_PAGE_MAX) {
        fprintf(stderr, "usenet: [usenet] page = \"%s\" is not a number from %d to %d: using %d\n",
                val, USENET_PAGE_MIN, USENET_PAGE_MAX, PAGE_DEFAULT);
        v = PAGE_DEFAULT;
    }
    c->page = (int)v;
}

int usenet_conf_is_new(void)
{
    char val[128];      // a shorter buffer would make a long value read as unset
    ace_config_get("usenet", "server", "", val, sizeof val);
    return val[0] == '\0';
}

int usenet_conf_save(const usenet_conf_t *c)
{
    char page[16];
    snprintf(page, sizeof page, "%d", c->page);
    if (ace_config_set("usenet", "server", c->server) < 0 || ace_config_set("usenet", "user", c->user) < 0
        || ace_config_set("usenet", "name", c->name) < 0 || ace_config_set("usenet", "email", c->email) < 0
        || ace_config_set("usenet", "page", page) < 0)
        return -1;
    return 0;
}

int usenet_conf_check(const usenet_conf_t *c, char *why, size_t n)
{
    char host[128];
    int port;
    if (mail_hostport(c->server, USENET_DEFAULT_PORT, host, sizeof host, &port) < 0) {
        snprintf(why, n, "The server must be a host name, or host:port with a port from 1 to 65535.");
        return -1;
    }
    if (c->page < USENET_PAGE_MIN || c->page > USENET_PAGE_MAX) {
        snprintf(why, n, "Articles per load must be from %d to %d.", USENET_PAGE_MIN, USENET_PAGE_MAX);
        return -1;
    }
    return 0;
}

// ---- The two files in $HOME ----------------------------------------------------------------

static void home_file(char *path, size_t n, const char *name)
{
    const char *home = getenv("HOME");
    snprintf(path, n, "%s/%s", home != NULL && home[0] != '\0' ? home : "/sd", name);
}

// Reads the file whole into out (cut at n-1). A missing file gives "" and 0.
static int read_file(const char *path, char *out, size_t n)
{
    out[0] = '\0';
    FILE *f = fopen(path, "r");
    if (f == NULL)
        return errno == ENOENT ? 0 : -1;
    size_t got = fread(out, 1, n - 1, f);
    bool bad = ferror(f) != 0;
    fclose(f);
    out[got] = '\0';
    return bad ? -1 : 0;
}

// Writes text to path through path.tmp and rename; mode is for the new file.
static int write_file(const char *path, const char *text, mode_t mode)
{
    char tmp[300];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (f == NULL)
        return -1;
    chmod(tmp, mode);   // a file system without modes ignores this
    size_t len = strlen(text);
    bool ok = fwrite(text, 1, len, f) == len;
    ok = fclose(f) == 0 && ok;
    if (!ok || rename(tmp, path) < 0) {
        int e = errno != 0 ? errno : EIO;
        remove(tmp);
        errno = e;
        return -1;
    }
    return 0;
}

int usenet_password_load(char *out, size_t n)
{
    char path[200];
    home_file(path, sizeof path, ".usenet-password");
    int rc = read_file(path, out, n);
    out[strcspn(out, "\r\n")] = '\0';
    return rc;
}

int usenet_password_save(const char *pass)
{
    char path[200], line[USENET_PASS_MAX + 2];
    home_file(path, sizeof path, ".usenet-password");
    snprintf(line, sizeof line, "%s\n", pass);
    int rc = write_file(path, line, 0600);
    memset(line, 0, sizeof line);
    return rc;
}

int usenet_signature_load(char *out, size_t n)
{
    char path[200];
    home_file(path, sizeof path, ".usenet-signature");
    return read_file(path, out, n);
}

int usenet_signature_save(const char *text)
{
    char path[200];
    home_file(path, sizeof path, ".usenet-signature");
    return write_file(path, text, 0644);
}
