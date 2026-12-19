// The Ace of Clubs calls of <ace/tls.h> (task 8.11): a TLS session on a
// socket fd (file_sock_tls_start, net.h's net_tls_*), with ABI types of
// their own and errno.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "esp_heap_caps.h"
#include "file.h"
#include "net.h"
#include "path.h"
#include "proc_own.h"
#include <ace/tls.h>

_Static_assert(sizeof ((ace_tls_info_t *)0)->version == sizeof ((net_tls_info_t *)0)->version
               && sizeof ((ace_tls_info_t *)0)->cipher == sizeof ((net_tls_info_t *)0)->cipher
               && sizeof ((ace_tls_info_t *)0)->subject == sizeof ((net_tls_info_t *)0)->subject
               && sizeof ((ace_tls_info_t *)0)->issuer == sizeof ((net_tls_info_t *)0)->issuer
               && sizeof ((ace_tls_info_t *)0)->fingerprint == sizeof ((net_tls_info_t *)0)->fingerprint,
               "ace/tls.h info");

#define CA_FILE_MAX (512 * 1024)   // the whole Mozilla bundle in PEM is ~220 KB

static int fail(int err)
{
    errno = -err;
    return -1;
}

static void say(char *err, size_t errlen, const char *what, const char *path, const char *why)
{
    if (err != NULL && errlen > 0)
        snprintf(err, errlen, "%s: %s: %s", what, path, why);
}

// Read the PEM file at path (relative to the current directory) into
// *pem ('\0'-terminated, kernel memory in PSRAM; the caller frees it).
// 0 or -errno, with err naming the file.
static int read_ca(const char *path, char **pem, size_t *len, char *err, size_t errlen)
{
    char full[PATH_SIZE];
    int r = proc_resolve(path, full);
    file_t *f = NULL;
    if (r == 0)
        r = file_open_path(full, O_RDONLY, 0, &f);
    struct stat st;
    if (r == 0)
        r = file_stat(f, &st);
    if (r == 0 && (st.st_size <= 0 || st.st_size > CA_FILE_MAX))
        r = -EIO;
    char *buf = NULL;
    if (r == 0 && (buf = heap_caps_malloc((size_t)st.st_size + 1, MALLOC_CAP_SPIRAM)) == NULL)
        r = -ENOMEM;
    size_t got = 0;
    while (r == 0 && got < (size_t)st.st_size) {
        ssize_t n = file_read(f, buf + got, (size_t)st.st_size - got);
        if (n < 0)
            r = (int)n;
        else if (n == 0)
            break;
        else
            got += (size_t)n;
    }
    if (f != NULL)
        file_close(f);
    if (r != 0) {
        free(buf);
        say(err, errlen, "CA file", path, r == -EIO ? "empty or too big" : strerror(-r));
        return r;
    }
    buf[got] = '\0';
    *pem = buf;
    *len = got + 1;
    return 0;
}

int proc_ace_tls_start(int fd, const ace_tls_opts_t *opts, char *err, size_t errlen)
{
    if (err != NULL && errlen > 0)
        err[0] = '\0';
    int r;
    PROC_USE use = { 0 };
    file_t *f = proc_file_at(fd, "ace_tls_start", &r, &use);
    if (f == NULL)
        return fail(r);
    if (file_sock(f) < 0)
        return fail(-ENOTSOCK);
    bool no_verify = opts != NULL && (opts->flags & ACE_TLS_NO_VERIFY);
    if (opts == NULL || (opts->hostname == NULL && !no_verify))
        return fail(-EINVAL);

    net_tls_opts_t o = { .hostname = opts->hostname, .no_verify = no_verify };
    char *pem = NULL;
    if (opts->ca_file != NULL && !no_verify) {
        r = read_ca(opts->ca_file, &pem, &o.ca_len, err, errlen);
        if (r != 0)
            return fail(r);
        o.ca_pem = pem;
    }
    net_tls_t *tls;
    char why[64] = "";
    r = net_tls_new(file_sock(f), &o, &tls, why, sizeof why);
    free(pem);   // parsed by now: nothing of the program's is held across the wait
    if (r == -EIO)
    {
        if (opts->ca_file != NULL)
            say(err, errlen, "CA file", opts->ca_file, why);
        else if (err != NULL && errlen > 0)
            snprintf(err, errlen, "built-in CA bundle: %s", why);
    }
    if (r != 0)
        return fail(r);
    r = file_sock_tls_start(f, tls, err, errlen);
    return r == 0 ? 0 : fail(r);
}

int proc_ace_tls_info(int fd, ace_tls_info_t *info)
{
    int r;
    PROC_USE use = { 0 };
    file_t *f = proc_file_at(fd, "ace_tls_info", &r, &use);
    if (f == NULL)
        return fail(r);
    if (info == NULL || file_sock(f) < 0)
        return fail(-EINVAL);
    net_tls_info_t in;
    r = file_sock_tls_info(f, &in);
    if (r != 0)
        return fail(r);
    memset(info, 0, sizeof *info);
    memcpy(info->version, in.version, sizeof info->version);
    memcpy(info->cipher, in.cipher, sizeof info->cipher);
    memcpy(info->subject, in.subject, sizeof info->subject);
    memcpy(info->issuer, in.issuer, sizeof info->issuer);
    info->not_after = in.not_after;
    info->verified = in.verified;
    memcpy(info->fingerprint, in.fingerprint, sizeof info->fingerprint);
    return 0;
}
