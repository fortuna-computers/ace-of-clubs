// Files on ESP-IDF's VFS. Plain POSIX calls, so the host tests run it on
// the host's files.
//
// FatFs refuses a second open of a file that is open for writing, so one
// writer and its readers could not share a file (`tail -f` of a growing
// log). Instead every open of the same path shares one VFS fd, an "open
// node"; each file_t keeps its own position and access mode, and seeks the
// shared fd to it under the node's lock before each read or write.
// Readers see what the writer wrote at once (the same FatFs object). A
// second writer is still refused (EACCES, FatFs's answer). Paths are
// compared exactly, so another spelling of the same FAT name ("A" for "a")
// falls through to FatFs, which refuses it as before.
#include "file_own.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct node {
    struct node *next;
    char *path;
    int fd;
    int fd_mode;          // O_RDONLY, O_WRONLY or O_RDWR: how fd is open
    off_t fd_pos;         // where fd is; -1: unknown
    int holders;          // file_t's on this node
    bool writer;          // one of them may write
    bool detached;        // off the list, fd closed (file_vfs_detach)
    pthread_mutex_t lock; // fd and fd_pos
} node_t;

struct vfs_file {
    node_t *node;
    off_t pos;
    int acc;              // this holder's O_ACCMODE
    bool append;
};

static node_t *nodes;   // every open node; under nodes_lock
static pthread_mutex_t nodes_lock = PTHREAD_MUTEX_INITIALIZER;

static bool can_read(int acc)  { return acc != O_WRONLY; }
static bool can_write(int acc) { return acc != O_RDONLY; }

// Put fd where this holder is; with the node locked.
static int seek_node(node_t *n, off_t pos)
{
    if (n->fd < 0)
        return -EIO;   // a reopen failed (reopen)
    if (n->fd_pos == pos)
        return 0;
    if (lseek(n->fd, pos, SEEK_SET) < 0) {
        n->fd_pos = -1;
        return -errno;
    }
    n->fd_pos = pos;
    return 0;
}

static ssize_t vfs_read(file_t *f, void *buf, size_t len)
{
    struct vfs_file *v = f->u.vfs;
    if (!can_read(v->acc))
        return -EBADF;
    node_t *n = v->node;
    pthread_mutex_lock(&n->lock);
    ssize_t r = 0;
    if (n->writer && n->fd >= 0) {
        // FatFs grows a file when it is seeked past its end, so a reader
        // must not seek there: end of file is a plain 0.
        struct stat st;
        if (fstat(n->fd, &st) == 0 && v->pos >= st.st_size) {
            pthread_mutex_unlock(&n->lock);
            return 0;
        }
    }
    if (r == 0)
        r = seek_node(n, v->pos);
    if (r == 0) {
        r = read(n->fd, buf, len);
        if (r < 0) {
            r = -errno;
            n->fd_pos = -1;
        } else {
            v->pos += r;
            n->fd_pos = v->pos;
        }
    }
    pthread_mutex_unlock(&n->lock);
    return r;
}

static ssize_t vfs_write(file_t *f, const void *buf, size_t len)
{
    struct vfs_file *v = f->u.vfs;
    if (!can_write(v->acc))
        return -EBADF;
    node_t *n = v->node;
    pthread_mutex_lock(&n->lock);
    ssize_t r = 0;
    if (v->append) {
        off_t end = n->fd >= 0 ? lseek(n->fd, 0, SEEK_END) : -1;
        r = end < 0 ? (n->fd < 0 ? -EIO : -errno) : 0;
        n->fd_pos = end;
        if (end >= 0)
            v->pos = end;
    }
    if (r == 0)
        r = seek_node(n, v->pos);
    if (r == 0) {
        r = write(n->fd, buf, len);
        if (r < 0) {
            r = -errno;
            n->fd_pos = -1;
        } else {
            v->pos += r;
            n->fd_pos = v->pos;
        }
    }
    pthread_mutex_unlock(&n->lock);
    return r;
}

static off_t vfs_lseek(file_t *f, off_t offset, int whence)
{
    struct vfs_file *v = f->u.vfs;
    node_t *n = v->node;
    off_t pos;
    switch (whence) {
    case SEEK_SET:
        pos = offset;
        break;
    case SEEK_CUR:
        pos = v->pos + offset;
        break;
    case SEEK_END:
        // Only compute the position: FatFs would grow the file on a seek
        // past the end (or wrap a negative one), so never seek the fd here.
        struct stat st;
        pthread_mutex_lock(&n->lock);
        int rc = n->fd >= 0 ? fstat(n->fd, &st) : -1;
        int err = n->fd < 0 ? EIO : errno;
        pthread_mutex_unlock(&n->lock);
        if (rc < 0)
            return -err;
        pos = st.st_size + offset;
        break;
    default:
        return -EINVAL;
    }
    if (pos < 0)
        return -EINVAL;
    v->pos = pos;
    return pos;
}

static void node_free(node_t *n)
{
    pthread_mutex_destroy(&n->lock);
    free(n->path);
    free(n);
}

static int vfs_close(file_t *f)
{
    struct vfs_file *v = f->u.vfs;
    node_t *n = v->node;
    bool writer = can_write(v->acc);
    free(v);
    pthread_mutex_lock(&nodes_lock);
    if (writer)
        n->writer = false;
    bool last = --n->holders == 0;
    if (last && !n->detached) {
        node_t **p = &nodes;
        while (*p != n)
            p = &(*p)->next;
        *p = n->next;
    }
    pthread_mutex_unlock(&nodes_lock);
    if (!last)
        return 0;
    int err = n->fd >= 0 && close(n->fd) < 0 ? -errno : 0;
    node_free(n);
    return err;
}

// The VFS gives every FAT file 0777; the fs module knows its real bits
// (fs_file_mode), from the path, so fstat() agrees with stat().
#ifdef ESP_PLATFORM
#include "fs.h"
static void fix_mode(const char *path, struct stat *st)
{
    mode_t mode;
    if (S_ISREG(st->st_mode) && fs_file_mode(path, &mode) == 0)
        st->st_mode = S_IFREG | mode;
}
#else
static void fix_mode(const char *path, struct stat *st) { (void)path, (void)st; }
#endif

static int vfs_stat(file_t *f, struct stat *st)
{
    node_t *n = f->u.vfs->node;
    pthread_mutex_lock(&n->lock);
    int err = n->fd < 0 ? -EIO : fstat(n->fd, st) < 0 ? -errno : 0;
    pthread_mutex_unlock(&n->lock);
    if (err == 0)
        fix_mode(n->path, st);
    return err;
}

static int vfs_truncate(file_t *f, off_t length)
{
    struct vfs_file *v = f->u.vfs;
    if (!can_write(v->acc))
        return -EINVAL;   // POSIX's answer for a file not open for writing
    node_t *n = v->node;
    pthread_mutex_lock(&n->lock);
    int err = n->fd < 0 ? -EIO : ftruncate(n->fd, length) < 0 ? -errno : 0;
    n->fd_pos = -1;
    pthread_mutex_unlock(&n->lock);
    return err;
}

static int vfs_sync(file_t *f)
{
    node_t *n = f->u.vfs->node;
    pthread_mutex_lock(&n->lock);
    int err = n->fd < 0 ? -EIO : fsync(n->fd) < 0 ? -errno : 0;
    pthread_mutex_unlock(&n->lock);
    return err;
}

static const file_ops_t vfs_ops = {
    .read = vfs_read, .write = vfs_write, .lseek = vfs_lseek, .close = vfs_close,
    .stat = vfs_stat, .truncate = vfs_truncate, .sync = vfs_sync,
};

// The node needs a mode its fd lacks: open the path again
// read-write (FatFs allows one open of a written file, so the old fd goes
// first). With nodes_lock held; the node's lock is taken here.
static int reopen(node_t *n)
{
    pthread_mutex_lock(&n->lock);
    if (n->fd >= 0)
        close(n->fd);
    n->fd = open(n->path, O_RDWR);
    int err = n->fd < 0 ? -errno : 0;
    if (n->fd < 0)   // put back what the holders had, if the file allows
        n->fd = open(n->path, n->fd_mode);
    else
        n->fd_mode = O_RDWR;
    n->fd_pos = -1;
    pthread_mutex_unlock(&n->lock);
    return err;
}

// Join the open node of path, which exists; with nodes_lock held.
static int join(node_t *n, int flags)
{
    int acc = flags & O_ACCMODE;
    if ((flags & O_CREAT) && (flags & O_EXCL))
        return -EEXIST;
    if (can_write(acc) && n->writer)
        return -EACCES;   // one writer at a time, as FatFs has it
    bool needs_more = (can_read(acc) && !can_read(n->fd_mode))
                      || (can_write(acc) && !can_write(n->fd_mode));
    if (needs_more) {
        int err = reopen(n);
        if (err != 0)
            return err;
    }
    if ((flags & O_TRUNC) && can_write(acc)) {
        pthread_mutex_lock(&n->lock);
        int err = ftruncate(n->fd, 0) < 0 ? -errno : 0;
        n->fd_pos = -1;
        pthread_mutex_unlock(&n->lock);
        if (err != 0)
            return err;
    }
    return 0;
}

static node_t *find(const char *path)
{
    for (node_t *n = nodes; n != NULL; n = n->next)
        if (strcmp(n->path, path) == 0)
            return n;
    return NULL;
}

// A new node for path, opened with flags; with nodes_lock held.
static int node_open(const char *path, int flags, mode_t mode, node_t **out)
{
    node_t *n = calloc(1, sizeof *n);
    char *copy = strdup(path);
    if (n == NULL || copy == NULL) {
        free(n);
        free(copy);
        return -ENOMEM;
    }
    // Appending is done here, per holder, not by the shared fd.
    int fd = open(path, flags & ~O_APPEND, mode);
    if (fd < 0) {
        int err = -errno;
        free(n);
        free(copy);
        return err;
    }
    n->path = copy;
    n->fd = fd;
    n->fd_mode = flags & O_ACCMODE;
    n->fd_pos = 0;
    pthread_mutex_init(&n->lock, NULL);
    n->next = nodes;
    nodes = n;
    *out = n;
    return 0;
}

int file_open_path(const char *path, int flags, mode_t mode, file_t **out)
{
    struct vfs_file *v = calloc(1, sizeof *v);
    file_t *f = file_new(&vfs_ops);
    if (v == NULL || f == NULL) {
        free(v);
        free(f);
        return -ENOMEM;
    }
    v->acc = flags & O_ACCMODE;
    v->append = (flags & O_APPEND) != 0;

    pthread_mutex_lock(&nodes_lock);
    node_t *n = find(path);
    int err = n != NULL ? join(n, flags) : node_open(path, flags, mode, &n);
    if (err == 0) {
        n->holders++;
        if (can_write(v->acc))
            n->writer = true;
    }
    pthread_mutex_unlock(&nodes_lock);

    if (err != 0) {
        free(v);
        free(f);
        return err;
    }
    v->node = n;
    f->u.vfs = v;
    *out = f;
    return 0;
}

int file_vfs_fd(file_t *f)
{
    return f->ops == &vfs_ops ? f->u.vfs->node->fd : -1;
}

// A node detached: its fd is already closed and it is off the list.
int file_vfs_detach(const char *prefix)
{
    size_t len = strlen(prefix);
    while (len > 1 && prefix[len - 1] == '/')
        len--;
    int count = 0;
    pthread_mutex_lock(&nodes_lock);
    node_t **p = &nodes;
    while (*p != NULL) {
        node_t *n = *p;
        bool under = strncmp(n->path, prefix, len) == 0
                     && (n->path[len] == '/' || n->path[len] == '\0');
        if (!under) {
            p = &n->next;
            continue;
        }
        *p = n->next;
        pthread_mutex_lock(&n->lock);
        if (n->fd >= 0)
            close(n->fd);
        n->fd = -1;   // holders now get -EIO (seek_node and friends)
        n->fd_pos = -1;
        n->detached = true;
        pthread_mutex_unlock(&n->lock);
        count++;
    }
    pthread_mutex_unlock(&nodes_lock);
    return count;
}
