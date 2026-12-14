// gzip and gunzip (task 3.15a): one source, built twice (programs/sh/gunzip/gunzip.c
// defines GZ_DECOMPRESS and includes this file). Built on zlib's gz* calls over
// file descriptors (sdk/zlib/).
//
//   gzip [-cdfk1-9] [file...]      gunzip [-cfk] [file...]
//
// No file, or "-": stdin to stdout. Compressing f writes f.gz, decompressing f.gz
// writes f (f.tgz: f.tar); the input is removed once the output is complete.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <zlib.h>

#ifdef GZ_DECOMPRESS
#define PROG "gunzip"
#define USAGE "usage: gunzip [-cfk] [file...]\n"
#define OPTIONS "cfk"
#else
#define PROG "gzip"
#define USAGE "usage: gzip [-cdfk1-9] [file...]\n"
#define OPTIONS "cdfk123456789"
#endif

#define BUF_SIZE 16384

static int opt_stdout, opt_force, opt_keep;
static int opt_decompress =
#ifdef GZ_DECOMPRESS
    1;
#else
    0;
#endif
static int opt_level = 6;
static char *buf;   // malloc'd: the stack is small

static int fail(const char *name, const char *why)
{
    fprintf(stderr, "%s: %s: %s\n", PROG, name, why);
    return 1;
}

static int write_all(int fd, const char *p, int n)
{
    while (n > 0) {
        int w = write(fd, p, n);
        if (w < 0)
            return -1;
        p += w;
        n -= w;
    }
    return 0;
}

// Output name for a file; false (with the message printed) when the suffix is wrong.
static int output_name(const char *name, char *out, size_t size)
{
    size_t n = strlen(name);
    if (opt_decompress) {
        if (n > 3 && !strcmp(name + n - 3, ".gz") && n - 3 < size) {
            memcpy(out, name, n - 3);
            out[n - 3] = 0;
        } else if (n > 4 && !strcmp(name + n - 4, ".tgz") && n < size) {
            memcpy(out, name, n - 4);
            strcpy(out + n - 4, ".tar");
        } else {
            fail(name, "unknown suffix -- ignored");
            return 0;
        }
    } else {
        if (n > 3 && !strcmp(name + n - 3, ".gz")) {
            fail(name, "already has .gz suffix -- unchanged");
            return 0;
        }
        if (n + 4 > size) {
            fail(name, "file name too long");
            return 0;
        }
        strcpy(out, name);
        strcat(out, ".gz");
    }
    return 1;
}

// Copies in_fd to out_fd, compressing or decompressing; 0 on success, else the
// message is printed (shown under `label`). The fds stay open.
static int transfer(int in_fd, int out_fd, const char *label)
{
    int ret = 1;
    // zlib closes the fd it is given: give it a copy.
    int zfd = dup(opt_decompress ? in_fd : out_fd);
    if (zfd < 0)
        return fail(label, strerror(errno));
    if (opt_decompress) {
        gzFile gz = gzdopen(zfd, "rb");
        if (!gz) {
            close(zfd);
            return fail(label, "out of memory");
        }
        int first = 1, n, code = Z_OK;
        for (;;) {
            n = gzread(gz, buf, BUF_SIZE);
            if (first && !opt_force && gzdirect(gz)) {
                gzclose(gz);
                return fail(label, "not in gzip format");
            }
            first = 0;
            if (n <= 0)
                break;
            if (write_all(out_fd, buf, n) < 0) {
                int e = errno;
                gzclose(gz);
                return fail(label, strerror(e));
            }
        }
        const char *msg = gzerror(gz, &code);
        if (n < 0 || code != Z_OK) {
            if (code == Z_ERRNO)
                msg = strerror(errno);
            else if (msg && !strncmp(msg, "<fd:", 4) && strstr(msg, ": "))
                msg = strstr(msg, ": ") + 2;   // zlib names the fd; we name the file
            fail(label, msg && *msg ? msg : "read error");
        } else {
            ret = 0;
        }
        gzclose(gz);
        return ret;
    }
    char mode[4] = { 'w', 'b', (char)('0' + opt_level), 0 };
    gzFile gz = gzdopen(zfd, mode);
    if (!gz) {
        close(zfd);
        return fail(label, "out of memory");
    }
    int n;
    ret = 0;
    while ((n = read(in_fd, buf, BUF_SIZE)) > 0) {
        if (gzwrite(gz, buf, n) != n) {
            int code;
            const char *msg = gzerror(gz, &code);
            ret = fail(label, code == Z_ERRNO ? strerror(errno) : msg);
            break;
        }
    }
    if (n < 0 && !ret)
        ret = fail(label, strerror(errno));
    if (gzclose(gz) != Z_OK && !ret)
        ret = fail(label, strerror(errno ? errno : EIO));
    return ret;
}

static int do_stdio(void)
{
    if (!opt_decompress && !opt_force && isatty(1)) {
        fprintf(stderr, PROG ": compressed data not written to a terminal (use -f)\n");
        return 1;
    }
    return transfer(0, 1, "stdin");
}

static int do_file(const char *name)
{
    struct stat st;
    char out_name[256];
    int out_fd = 1;
    if (stat(name, &st) < 0)
        return fail(name, strerror(errno));
    if (S_ISDIR(st.st_mode))
        return fail(name, "is a directory -- ignored");
    if (!opt_stdout) {
        if (!output_name(name, out_name, sizeof out_name))
            return 1;
        if (!opt_force && stat(out_name, &st) == 0)
            return fail(out_name, "already exists -- not overwritten");
    } else if (!opt_decompress && !opt_force && isatty(1)) {
        fprintf(stderr, PROG ": compressed data not written to a terminal (use -f)\n");
        return 1;
    }
    int in_fd = open(name, O_RDONLY);
    if (in_fd < 0)
        return fail(name, strerror(errno));
    if (!opt_stdout) {
        out_fd = open(out_name, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        if (out_fd < 0) {
            int e = errno;
            close(in_fd);
            return fail(out_name, strerror(e));
        }
    }
    int ret = transfer(in_fd, out_fd, name);
    close(in_fd);
    if (!opt_stdout) {
        if (close(out_fd) < 0 && !ret)
            ret = fail(out_name, strerror(errno));
        if (ret)
            unlink(out_name);   // no partial output
        else if (!opt_keep && unlink(name) < 0)
            ret = fail(name, strerror(errno));
    }
    return ret;
}

int main(int argc, char **argv)
{
    int i = 1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) {
            i++;
            break;
        }
        for (const char *p = argv[i] + 1; *p; p++) {
            if (!strchr(OPTIONS, *p)) {
                fprintf(stderr, USAGE);
                return 1;
            }
            switch (*p) {
            case 'c': opt_stdout = 1; break;
            case 'd': opt_decompress = 1; break;
            case 'f': opt_force = 1; break;
            case 'k': opt_keep = 1; break;
            default: opt_level = *p - '0'; break;
            }
        }
    }
    buf = malloc(BUF_SIZE);
    if (!buf) {
        fprintf(stderr, PROG ": out of memory\n");
        return 1;
    }
    int status = 0;
    if (i == argc) {
        status = do_stdio();
    } else {
        for (; i < argc; i++)
            status |= !strcmp(argv[i], "-") ? do_stdio() : do_file(argv[i]);
    }
    return status;
}
