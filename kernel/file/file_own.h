// The inside of a file_t, for the file kinds (file_vfs.c, file_tty.c,
// file_pipe.c, file_dir.c, file_mem.c, file_mq.c, file_pcm.c, file_sock.c, file_gfx.c,
// file_pty.c).
// Private to the file module.
#pragma once

#include "file.h"

#include <sys/stat.h>

// What one kind of file does. close releases the kind's own resources;
// the file_t itself is freed by file_close.
typedef struct {
    ssize_t (*read)(file_t *f, void *buf, size_t len);
    ssize_t (*write)(file_t *f, const void *buf, size_t len);
    off_t (*lseek)(file_t *f, off_t offset, int whence);
    int (*close)(file_t *f);
    int (*stat)(file_t *f, struct stat *st);   // 0 or -errno
    int (*truncate)(file_t *f, off_t length);  // 0 or -errno; NULL: -EINVAL
    int (*sync)(file_t *f);                    // 0 or -errno; NULL: -EINVAL
    // What f is ready for now (file_poll): POLLIN, POLLOUT, POLLERR,
    // POLLHUP. NULL: always POLLIN and POLLOUT.
    short (*poll)(file_t *f);
    // The access mode and O_NONBLOCK (file_flags), and setting O_NONBLOCK.
    // NULL: O_RDWR, and O_NONBLOCK is ignored.
    int (*flags)(const file_t *f);
    void (*set_nonblock)(file_t *f, bool on);
    bool tty;
} file_ops_t;

struct file {
    const file_ops_t *ops;
    int refs;            // holders; changed atomically (any task may let go)
    union {
        struct vfs_file *vfs;   // VFS file (file_vfs.c)
        tty_t *tty;      // terminal
        struct pty *pty;     // a pty's master side (file_pty.c)
        struct {
            struct pipe *p;     // the pipe both ends share
            int flags;          // O_NONBLOCK, this end's own (file_pipe.c)
        } pipe;             // either end of a pipe
        char *dir_path;      // directory: its absolute path (file_dir.c)
        struct mem_file *mem;   // memory file (file_mem.c)
        struct {
            ipc_mq_t *q;
            int flags;          // O_ACCMODE bits and O_NONBLOCK (file_mq.c)
        } mq;               // message queue
        struct {
            struct audio_pcm *s;
            int flags;          // O_NONBLOCK (file_pcm.c)
            void *space;        // FreeRTOS semaphore the mixer's space hook gives
        } pcm;              // PCM output stream
        struct {
            int s;              // lwIP's socket (net.h)
            int flags;          // O_NONBLOCK (file_sock.c)
            bool stream;        // SOCK_STREAM
            unsigned timeout_ms[2];   // [0] receive, [1] send; 0: none
            struct net_tls *tls;      // TLS session (net.h), from its handshake on
            bool tls_ready;           // the handshake is done: I/O goes through tls
        } sock;             // socket
        struct {
            bool events;        // reads the card's events (gfx.h)
            int flags;          // O_NONBLOCK (file_gfx.c)
        } gfx;              // graphics card
    } u;
};

// A VFS file's fd in ESP-IDF's table (shared by every open of its path),
// or -1 for another kind. For tests and debug output.
int file_vfs_fd(file_t *f);

// A new file of the given kind with one holder, or NULL when memory runs out.
file_t *file_new(const file_ops_t *ops);

// What a kind that waits (terminal, pipe) asks before each read or write
// and each wait step: true to go on (file_set_wait_check).
bool file_wait_go_on(void);
