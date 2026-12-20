// mail_conf: see mail_conf.h.
#include "mail_conf.h"

#include <ace/config.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef enum { K_STR, K_NUM, K_BOOL } kind_t;

typedef struct {
    const char *key;
    kind_t kind;
    const char *dflt;
    int min, max;               // K_NUM
    size_t off, size;           // where it lives in mail_conf_t (K_STR: the array's size)
} key_t_;

#define STR(k, d, f) { k, K_STR, d, 0, 0, offsetof(mail_conf_t, f), sizeof(((mail_conf_t *)0)->f) }
#define NUM(k, d, lo, hi, f) { k, K_NUM, d, lo, hi, offsetof(mail_conf_t, f), 0 }
#define BOOL(k, d, f) { k, K_BOOL, d, 0, 0, offsetof(mail_conf_t, f), 0 }

static const key_t_ keys[] = {
    STR("imap", MAIL_IMAP_DEFAULT, imap),
    STR("smtp", MAIL_SMTP_DEFAULT, smtp),
    STR("user", "", user),
    STR("name", "", name),
    NUM("check", "5", 0, 1440, check),
    NUM("page", "50", 10, 200, page),
    BOOL("html", "yes", html),
    BOOL("remote_images", "no", remote_images),
    BOOL("mark_read", "yes", mark_read),
    BOOL("sent_copy", "no", sent_copy),
    BOOL("confirm_delete", "yes", confirm_delete),
};
#define NKEYS (sizeof keys / sizeof keys[0])

static bool parse_bool(const char *s, bool dflt)
{
    if (strcasecmp(s, "yes") == 0 || strcmp(s, "1") == 0 || strcasecmp(s, "true") == 0 || strcasecmp(s, "on") == 0)
        return true;
    if (strcasecmp(s, "no") == 0 || strcmp(s, "0") == 0 || strcasecmp(s, "false") == 0 || strcasecmp(s, "off") == 0)
        return false;
    return dflt;
}

static bool parse_num(const char *s, int lo, int hi, int *out)
{
    char *end;
    errno = 0;
    long v = strtol(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0' || v < lo || v > hi)
        return false;
    *out = (int)v;
    return true;
}

void mail_conf_load(mail_conf_t *c)
{
    memset(c, 0, sizeof *c);
    for (size_t i = 0; i < NKEYS; i++) {
        const key_t_ *k = &keys[i];
        char val[160];
        ace_config_get("mail", k->key, k->dflt, val, sizeof val);
        char *dst = (char *)c + k->off;
        switch (k->kind) {
        case K_STR:
            snprintf(dst, k->size, "%s", val);
            break;
        case K_NUM: {
            int v;
            if (!parse_num(val, k->min, k->max, &v)) {
                fprintf(stderr, "mail: [mail] %s = \"%s\" is not a number from %d to %d: using %s\n",
                        k->key, val, k->min, k->max, k->dflt);
                parse_num(k->dflt, k->min, k->max, &v);
            }
            *(int *)dst = v;
            break;
        }
        case K_BOOL:
            *(bool *)dst = parse_bool(val, parse_bool(k->dflt, false));
            break;
        }
    }
}

int mail_conf_save(const mail_conf_t *c)
{
    for (size_t i = 0; i < NKEYS; i++) {
        const key_t_ *k = &keys[i];
        const char *src = (const char *)c + k->off;
        char val[160];
        switch (k->kind) {
        case K_STR: snprintf(val, sizeof val, "%s", src); break;
        case K_NUM: snprintf(val, sizeof val, "%d", *(const int *)src); break;
        case K_BOOL: snprintf(val, sizeof val, "%s", *(const bool *)src ? "yes" : "no"); break;
        }
        if (ace_config_set("mail", k->key, val) < 0)
            return -1;
    }
    return 0;
}

int mail_hostport(const char *hp, int def_port, char *host, size_t n, int *port)
{
    *port = def_port;
    const char *colon = strrchr(hp, ':');
    size_t len = colon != NULL ? (size_t)(colon - hp) : strlen(hp);
    if (len == 0 || len >= n) {
        errno = EINVAL;
        return -1;
    }
    if (colon != NULL && !parse_num(colon + 1, 1, 65535, port)) {
        errno = EINVAL;
        return -1;
    }
    memcpy(host, hp, len);
    host[len] = '\0';
    return 0;
}

int mail_conf_check(const mail_conf_t *c, char *why, size_t n)
{
    char host[128];
    int port;
    if (mail_hostport(c->imap, MAIL_IMAP_PORT, host, sizeof host, &port) < 0) {
        snprintf(why, n, "The IMAP server must be a host name, or host:port with a port from 1 to 65535.");
        return -1;
    }
    if (mail_hostport(c->smtp, MAIL_SMTP_PORT, host, sizeof host, &port) < 0) {
        snprintf(why, n, "The SMTP server must be a host name, or host:port with a port from 1 to 65535.");
        return -1;
    }
    if (c->user[0] == '\0') {
        snprintf(why, n, "The user (your address) is empty.");
        return -1;
    }
    for (size_t i = 0; i < NKEYS; i++) {
        if (keys[i].kind != K_NUM)
            continue;
        int v = *(const int *)((const char *)c + keys[i].off);
        if (v < keys[i].min || v > keys[i].max) {
            snprintf(why, n, "%s must be from %d to %d.",
                     strcmp(keys[i].key, "check") == 0 ? "Check every (minutes)" : "Messages per load",
                     keys[i].min, keys[i].max);
            return -1;
        }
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

int mail_password_load(char *out, size_t n)
{
    char path[200];
    home_file(path, sizeof path, ".mail-password");
    int rc = read_file(path, out, n);
    out[strcspn(out, "\r\n")] = '\0';
    return rc;
}

int mail_password_save(const char *pass)
{
    char path[200], line[MAIL_PASS_MAX + 2];
    home_file(path, sizeof path, ".mail-password");
    snprintf(line, sizeof line, "%s\n", pass);
    int rc = write_file(path, line, 0600);
    memset(line, 0, sizeof line);
    return rc;
}

int mail_signature_load(char *out, size_t n)
{
    char path[200];
    home_file(path, sizeof path, ".mail-signature");
    return read_file(path, out, n);
}

int mail_signature_save(const char *text)
{
    char path[200];
    home_file(path, sizeof path, ".mail-signature");
    return write_file(path, text, 0644);
}
