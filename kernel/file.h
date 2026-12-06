// Open files: what a process's file descriptors point to, like Linux's
// struct file.
//
// A file_t is one open thing: a terminal, a file on the VFS, one end of
// a pipe, a directory, a buffer in memory or a message queue. read, write, lseek and close work the same on every kind; each
// kind does them its own way. A file is reference-counted: several fds (0, 1
// and 2 on one terminal) and stdio streams can share it, and it is really
// closed when the last holder lets go. The proc module keeps each process's
// fd table on top of this; see .claude/modules/kernel/files.md.
//
// Errors are returned as negative errno values.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

struct stat;

typedef struct tty tty_t;     // drivers/tty.h
typedef struct file file_t;
typedef struct ipc_mq ipc_mq_t;   // ipc.h

// Open the file at path (absolute) on the VFS. flags and mode are open()'s
// (O_RDONLY, O_CREAT...). Returns 0 and the file (one holder) in *out, or
// the VFS's error: -ENOENT, -EACCES, -ENFILE...; -ENOMEM.
int file_open_path(const char *path, int flags, mode_t mode, file_t **out);

// A file on a terminal (one holder), or NULL when memory runs out.
file_t *file_open_tty(tty_t *tty);

// A new pipe: bytes written to *write_end are read, in order, from
// *read_end. Each end has one holder. A read waits for data and returns 0
// (end of file) once the pipe is empty and the write end closed; a write
// waits for room and returns -EPIPE once the read end is closed. Writes of
// up to 512 bytes go in whole. Returns 0, or -ENOMEM.
int file_open_pipe(file_t **read_end, file_t **write_end);

// A directory, opened only to name paths relative to it (openat() and the
// other *at calls). It holds just the directory's absolute path, not an
// open FatFs directory, so it costs no file-system handle. Reads give
// -EISDIR, writes -EBADF, lseek -ESPIPE. Returns 0 and the file (one
// holder) in *out; -ENOTDIR when path is not a directory, -ENOENT when it
// does not exist, -ENAMETOOLONG, -ENOMEM.
int file_open_dir(const char *path, file_t **out);

// The absolute path of the directory f is open on, or NULL when f is not
// a directory. Valid while f is.
const char *file_dir_path(const file_t *f);

// A read-only file holding a copy of the size bytes at buf (fmemopen's "r"
// mode): reads stop at size; writes give -EBADF; lseek may not go past the
// end (-EINVAL). Returns 0 and the file (one holder) in *out, or -ENOMEM.
int file_open_mem(const void *buf, size_t size, file_t **out);

// The most a temporary file (file_open_tmp) holds.
#define FILE_TMP_MAX (1024 * 1024)

// An empty read/write file in memory (PSRAM), for tmpfile(): it grows as
// it is written, up to FILE_TMP_MAX bytes (then writes give -EFBIG, or
// -ENOSPC when memory runs out first), and its bytes are freed when its
// last holder closes it. lseek may go past the end; a write there fills
// the gap with zeros, as on a disk. Returns 0 and the file (one holder) in
// *out, or -ENOMEM.
int file_open_tmp(file_t **out);

// A file on message queue q (ipc.h), taking over one of the caller's
// holders of q: closing the file lets go of it. flags: O_RDONLY, O_WRONLY
// or O_RDWR, and O_NONBLOCK. read and write take and add one whole message
// (read's buffer must fit the queue's message size). Returns 0 and the
// file (one holder) in *out, or -ENOMEM (q is still the caller's then).
int file_open_mq(ipc_mq_t *q, int flags, file_t **out);

// The queue f is on, or NULL when f is not a message queue.
ipc_mq_t *file_mq(const file_t *f);

// A queue file's flags (access mode and O_NONBLOCK), and setting
// O_NONBLOCK on it (every fd sharing the file sees it, as on Unix).
int file_mq_flags(const file_t *f);
void file_mq_set_nonblock(file_t *f, bool on);

// Add one message to a queue file, or take the oldest, waiting up to ticks
// for room or a message (portMAX_DELAY: no limit; O_NONBLOCK: no wait). The
// wait asks the wait check every 100 ms, like a pipe's. Returns 0 (send),
// the message's length (receive), or -EBADF (opened the other way),
// -EMSGSIZE, -EAGAIN (O_NONBLOCK, full or empty), -ETIMEDOUT, -EINTR (the
// wait check said stop).
int file_mq_send(file_t *f, const void *msg, size_t len, unsigned ticks);
ssize_t file_mq_receive(file_t *f, void *buf, size_t len, unsigned ticks);

// Read up to len bytes. Returns the bytes read, 0 at end of file, or
// -errno. A terminal or pipe read waits for input (see
// file_set_wait_check).
ssize_t file_read(file_t *f, void *buf, size_t len);

// Write len bytes. Returns the bytes written or -errno (-EPIPE: a pipe
// with no reader left; -EBADF: the read end of a pipe).
ssize_t file_write(file_t *f, const void *buf, size_t len);

// Move the file position like lseek(). Returns the new position, or -errno
// (-ESPIPE on a terminal or pipe).
off_t file_lseek(file_t *f, off_t offset, int whence);

// What fstat() gives for f: a VFS file's own, a directory's path's; a
// terminal S_IFCHR, a pipe S_IFIFO (size 0), a memory file S_IFREG with its
// size. Fields a kind does not know are 0. Returns 0 or -errno.
int file_stat(file_t *f, struct stat *st);

// Cut or extend (with zeros) a file to length bytes, like ftruncate(); the
// position stays. Only VFS files and temporary files (file_open_tmp) can:
// others give -EINVAL, as does a negative length. Returns 0 or -errno.
int file_truncate(file_t *f, off_t length);

// Whether f is a terminal.
bool file_is_tty(const file_t *f);

// The terminal f is on, or NULL when f is not a terminal.
tty_t *file_tty(const file_t *f);

// One more holder of f. Returns f.
file_t *file_ref(file_t *f);

// The holder lets go of f; the last one closes it. Returns 0, or the error
// of closing it (a VFS file's buffered data could not be written).
int file_close(file_t *f);

// What a terminal, pipe or queue read or write asks before it starts, and every
// 100 ms while it waits: true to go on. A false check drops the write and
// makes the read return end of file. The check may also not return at all
// (the process module ends a process that was asked to stop). NULL, the
// start: always go on. Set once at boot.
void file_set_wait_check(bool (*check)(void));

// What f is ready for now, without waiting: the poll() bits of events
// (POLLIN, POLLRDNORM, POLLOUT) a read or write would not wait for, plus
// POLLERR and POLLHUP whether asked or not (<sys/poll.h>). Pipes, terminals
// and message queues look; every other kind is always ready, as regular
// files are on Unix.
short file_poll(file_t *f, short events);

// Waiting for several files (poll()). A poller registers, looks at its
// files with file_poll, and if none is ready waits; any change in a pipe,
// queue or terminal nudges every registered poller (file_poll_wake), which
// then looks again. Registering before looking means a change in between
// is not lost: the wait returns at once.
//
// file_poll_begin registers the calling task; false when 64 pollers
// already wait (the caller then waits in short steps). file_poll_wait
// sleeps until a nudge or until ticks pass (portMAX_DELAY: no limit).
// file_poll_end unregisters; call it once for each true begin.
bool file_poll_begin(void);
void file_poll_wait(unsigned ticks);
void file_poll_end(void);

// Nudge every registered poller: something may have become ready. Any
// task may call it, often; the file kinds do after each change.
void file_poll_wake(void);
