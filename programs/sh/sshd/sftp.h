// SFTP version 3 server engine for sshd (task 14.12d), draft-ietf-secsh-filexfer-02 as
// OpenSSH's sftp-server speaks it. No sockets: the caller feeds the bytes of the "sftp"
// subsystem channel and sends what sftp_output() gives. Files go through a table of
// functions, so the host test runs it on a temp folder.
//
// The tree and its rules are in sftp_path.h. Handles: at most SFTP_HANDLES per session.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <sys/stat.h>
#include <sys/types.h>

#define SFTP_HANDLES    8
#define SFTP_MAX_PACKET (256 * 1024)   // longest request; a longer one ends the session
#define SFTP_MAX_READ   (32 * 1024)    // most bytes in one DATA answer
#define SFTP_OUT_MAX    (64 * 1024)    // sftp_feed stops taking packets above this much waiting output

// File calls. Paths are canonical and absolute (`/sd/x`, `/sys/y`); each call behaves like
// the POSIX one of the same name and sets errno. `ctx` is passed back unchanged.
typedef struct sftp_fs {
	void *ctx;
	int (*open)(void *ctx, const char *path, int flags, int mode);
	int (*close)(void *ctx, int fd);
	off_t (*lseek)(void *ctx, int fd, off_t off, int whence);
	ssize_t (*read)(void *ctx, int fd, void *buf, size_t n);
	ssize_t (*write)(void *ctx, int fd, const void *buf, size_t n);
	int (*stat)(void *ctx, const char *path, struct stat *st);
	void *(*opendir)(void *ctx, const char *path);
	const char *(*readdir)(void *ctx, void *dir);   // next name, NULL at the end; valid until the next call
	int (*closedir)(void *ctx, void *dir);
	int (*unlink)(void *ctx, const char *path);
	int (*mkdir)(void *ctx, const char *path);
	int (*rmdir)(void *ctx, const char *path);
	int (*rename)(void *ctx, const char *from, const char *to);
} sftp_fs_t;

typedef struct sftp sftp_t;

// A session. `home` is an absolute path: where relative paths start (`.` is home).
// NULL when out of memory. `fs` must outlive the session.
sftp_t *sftp_new(const sftp_fs_t *fs, const char *home);

// Closes every open handle and frees the session.
void sftp_free(sftp_t *s);

// Takes bytes of the client's stream and handles every complete request. Returns how many
// bytes it took (all of them, unless more than SFTP_OUT_MAX bytes of answers are waiting:
// the caller keeps the rest and feeds it again once sftp_output_done() drained some), or
// -1 when the stream is broken (a bad length, a request before INIT, out of memory): the
// session must end.
ssize_t sftp_feed(sftp_t *s, const uint8_t *data, size_t n);

// The answers waiting to be sent: *p points to them, the result is their length (0: none).
// The bytes stay valid until the next sftp_feed or sftp_output_done.
size_t sftp_output(sftp_t *s, const uint8_t **p);

// n bytes of what sftp_output gave have been sent.
void sftp_output_done(sftp_t *s, size_t n);
