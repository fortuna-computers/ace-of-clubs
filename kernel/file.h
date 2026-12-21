// Open files: what a process's file descriptors point to, like Linux's
// struct file.
//
// A file_t is one open thing: a terminal, a file on the VFS, one end of
// a pipe, a directory, a buffer in memory, a message queue, a socket or a
// pty's master side.
// read, write, lseek and close work the same on every kind; each
// kind does them its own way. A file is reference-counted: several fds (0, 1
// and 2 on one terminal) and stdio streams can share it, and it is really
// closed when the last holder lets go. The proc module keeps each process's
// fd table on top of this; see .claude/modules/kernel/files.md.
//
// Errors are returned as negative errno values.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

struct stat;
struct sockaddr;
struct msghdr;

typedef struct tty tty_t;     // drivers/tty.h
typedef struct file file_t;
typedef struct ipc_mq ipc_mq_t;
typedef struct audio_pcm audio_pcm_t;   // audio.h

// Open the file at path (absolute) on the VFS. flags and mode are open()'s
// (O_RDONLY, O_CREAT...). Returns 0 and the file (one holder) in *out, or
// the VFS's error: -ENOENT, -EACCES, -ENFILE...; -ENOMEM.
int file_open_path(const char *path, int flags, mode_t mode, file_t **out);

// For a forced unmount: detach every open VFS file whose path is prefix or
// under it. Each one's VFS fd is closed (so its number can be reused) and
// the file is forgotten by later opens; the holders keep their file_t, and
// reads, writes, stat and sync on it give -EIO until they close it.
// Returns how many files were detached.
int file_vfs_detach(const char *prefix);

// A file on a terminal (one holder), or NULL when memory runs out. The
// terminal counts its files (tty_file_opened): a pty's slave side lasts
// while one is open.
file_t *file_open_tty(tty_t *tty);

// A new pseudo-terminal (drivers/pty.h) of rows x cols: *master is its
// master side (reads give what the slave side printed, writes type; not a
// terminal: file_is_tty is false; reads and writes wait in 100 ms steps
// that ask the wait check; O_NONBLOCK is ignored), *slave a
// terminal file on its TTY. Each has one holder. Returns 0, -EINVAL (size
// outside 1..TTY_SIZE_MAX), -ENOSPC (PTY_MAX ptys open) or -ENOMEM.
int file_open_pty(unsigned rows, unsigned cols, file_t **master, file_t **slave);

// The pty f is the master side of, or NULL when f is not one.
struct pty *file_pty(const file_t *f);

// A new pipe: bytes written to *write_end are read, in order, from
// *read_end. Each end has one holder. A read waits for data and returns 0
// (end of file) once the pipe is empty and the write end closed; a write
// waits for room and returns -EPIPE once the read end is closed. Writes of
// up to 512 bytes go in whole. An end with O_NONBLOCK (its own:
// file_set_nonblock) never waits: -EAGAIN instead, or a longer write's
// bytes that fitted. Returns 0, or -ENOMEM.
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

// A write-only file on PCM stream s (audio.h), taking it over: closing the
// file closes the stream (what is queued plays out). write converts and queues
// samples, waiting for room unless O_NONBLOCK (then a short write, or -EAGAIN
// when nothing fits). read is -EBADF, lseek -ESPIPE. Returns 0 and the file
// (one holder) in *out, or -ENOMEM (s is still the caller's then).
int file_open_pcm(audio_pcm_t *s, file_t **out);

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

// A file on lwIP socket s (net.h), taking it over: closing the file closes
// the socket. nonblock: O_NONBLOCK from the start. read and write are recv
// and send with no flags. Returns 0 and the file (one holder) in *out, or
// -errno (s is still the caller's then).
int file_open_sock(int s, bool nonblock, file_t **out);

// The lwIP socket f is on, or -1 when f is not a socket.
int file_sock(const file_t *f);

// The socket calls that may wait (net.h has the rest, on file_sock(f)).
// Each tries; when lwIP says "not now" it waits in 10 ms steps, asking the
// wait check before each try, unless the file is O_NONBLOCK or flags has
// MSG_DONTWAIT (then -EAGAIN at once). SO_RCVTIMEO/SO_SNDTIMEO are kept
// here (file_sock_set_timeout: ms, 0 none): when one runs out, -EAGAIN.
// A blocking stream send takes all of len (fewer bytes only when an error
// or a stop comes after some went); MSG_WAITALL makes a stream receive
// wait for all of len (or the end of the stream). A stop gives -EINTR.
// connect: 0, -EINPROGRESS (O_NONBLOCK, or the send timeout ran out), or
// the connection's error (-ECONNREFUSED...). accept: the new connection's
// lwIP socket.
ssize_t file_sock_send(file_t *f, const void *buf, size_t len, int flags,
                       const struct sockaddr *to, uint32_t tolen);
ssize_t file_sock_recv(file_t *f, void *buf, size_t len, int flags,
                       struct sockaddr *from, uint32_t *fromlen);
ssize_t file_sock_sendmsg(file_t *f, const struct msghdr *msg, int flags);
ssize_t file_sock_recvmsg(file_t *f, struct msghdr *msg, int flags);
int file_sock_accept(file_t *f, struct sockaddr *addr, uint32_t *len);
int file_sock_connect(file_t *f, const struct sockaddr *addr, uint32_t len);
void file_sock_set_timeout(file_t *f, bool send, unsigned ms);
unsigned file_sock_timeout(const file_t *f, bool send);

// shutdown(): on a TLS socket, SHUT_WR and SHUT_RDWR send close_notify
// first (one try). 0 or -errno.
int file_sock_shutdown(file_t *f, int how);

// TLS (task 8.11): upgrade connected TCP socket f to TLS in place, with
// session tls (net_tls_new on file_sock(f)), which f takes over in every
// case (freed on failure). Blocks through the handshake even when
// O_NONBLOCK, in the same 10 ms steps, the receive timeout applying
// (-ETIMEDOUT). From then on read, write, send, recv and poll carry the
// decrypted stream, and the last close sends close_notify and frees the
// session. On failure f is still a plain socket and err (may be NULL)
// says why. -EINVAL (not TCP), -ENOTCONN, -EALREADY (TLS already, or a
// handshake going on), -ENOMEM, -ECONNABORTED (handshake or certificate
// check failed), -ETIMEDOUT, -EINTR. With a session, send/recv take only
// MSG_DONTWAIT and MSG_NOSIGNAL (-EOPNOTSUPP for others), an address
// gives -EISCONN, and sendmsg/recvmsg give -EOPNOTSUPP.
struct net_tls;
struct net_tls_info;
int file_sock_tls_start(file_t *f, struct net_tls *tls, char *err, size_t errlen);

// The session's details: 0, or -EINVAL when f has no TLS session.
int file_sock_tls_info(file_t *f, struct net_tls_info *info);

// A file on the graphics card (gfx.h; ace_gpu_open): writes send command
// bytes, each write whole; with events, reads take whole events (waiting,
// in 100 ms steps that ask the wait check, unless O_NONBLOCK) and POLLIN
// says one is waiting. Without events, reads give -EBADF. Returns 0 and the
// file (one holder) in *out, or gfx_open's -EBUSY or -ENODEV; -ENOMEM.
int file_open_gfx(bool events, file_t **out);

// f's flags as fcntl(F_GETFL) gives them: the access mode and O_NONBLOCK.
// Queues, sockets, pipe ends, PCM streams and the graphics card keep
// O_NONBLOCK (file_set_nonblock; every fd sharing the file sees it, as on
// Unix); other kinds say O_RDWR and ignore it.
int file_flags(const file_t *f);
void file_set_nonblock(file_t *f, bool on);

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

// Write what is buffered for f to the card, like fsync(). VFS files flush
// FatFs's cache; temporary files and directories have nothing to flush (0).
// Others (terminals, pipes, sockets...) give -EINVAL, as POSIX says.
// Returns 0 or -errno.
int file_sync(file_t *f);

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
// POLLERR and POLLHUP whether asked or not (<sys/poll.h>). Pipes, terminals,
// message queues and sockets look; every other kind is always ready, as
// regular files are on Unix. Sockets nudge no one (lwIP has no hook): a
// poller with a socket in its set looks again every 10 ms.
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
