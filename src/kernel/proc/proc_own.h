// What a process owns besides its task: memory (proc_mem.c), its fd table
// and current directory (proc_files.c) and its stdio streams
// (proc_stream.c). Private to the proc module.
//
// Programs reach the functions below through loader/symbols.txt (malloc
// means proc_malloc, and so on); they are not part of proc.h. They behave
// like the C library's: -1 or NULL with errno set on failure.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <sys/types.h>

#include "proc_table.h"

typedef struct tty tty_t;

// proc.c: lock the table and find the calling process's record (NULL for a
// kernel task). Every call needs a proc_unlock().
proc_rec_t *proc_lock_self(void);
void proc_unlock(void);

// proc.c, called before every terminal read and write (file_set_tty_check).
// It ends the calling process if proc_kill() asked it to stop, and returns
// false when the process is already closing its streams after a kill, so
// its leftover output is dropped.
bool proc_io_check(void);

// proc_stream.c: give rec fds 0, 1 and 2 on tty and stdin, stdout, stderr
// on them (rec->streams[0..2]): stdout line-buffered, stderr unbuffered.
// Called with the lock held, before the process runs. Returns false (and
// opens nothing) when memory runs out.
bool proc_stdio_open(proc_rec_t *rec, tty_t *tty);

// proc_stream.c: make rec's standard streams the calling task's stdin,
// stdout and stderr. Called by the process's own task as it starts.
void proc_stdio_use(proc_rec_t *rec);

// What the kernel took back from an ended process.
typedef struct {
    size_t blocks;    // malloc blocks it never freed
    size_t bytes;
    proc_stream_t *streams[PROC_FILES_MAX];   // streams to close (flushing them)
    size_t stream_count;
    file_t *files[PROC_FILES_MAX];   // its fds' files, to let go of after the streams
    size_t file_count;
} proc_leftovers_t;

// Free rec's memory and take its streams and fds out of the record; they
// are closed with proc_close_leftovers, outside the table lock (closing can
// block on the SD card). Called with the lock held, once its program no
// longer runs. forced: its task was deleted, and ESP-IDF closes its stdin,
// stdout and stderr itself (maybe later, from another task), so those are
// cut off their files instead (writes dropped, reads see end of file).
void proc_take_leftovers(proc_rec_t *rec, proc_leftovers_t *left, bool forced);
void proc_close_leftovers(const proc_leftovers_t *left);

// The program ABI: memory (proc_mem.c).
void *proc_malloc(size_t size);
void *proc_malloc_fast(size_t size);
void *proc_calloc(size_t count, size_t size);
void *proc_realloc(void *ptr, size_t size);
void proc_free(void *ptr);
char *proc_strdup(const char *s);

// Paths and fds (proc_files.c). Relative paths start at the current
// directory.
int proc_open(const char *path, int flags, ...);
int proc_close(int fd);
ssize_t proc_read(int fd, void *buf, size_t len);
ssize_t proc_write(int fd, const void *buf, size_t len);
off_t proc_lseek(int fd, off_t offset, int whence);
int proc_isatty(int fd);
int proc_libc_chdir(const char *path);
char *proc_libc_getcwd(char *buf, size_t size);
int proc_remove(const char *path);
int proc_rename(const char *from, const char *to);

// stdio streams on fds (proc_stream.c).
FILE *proc_fopen(const char *path, const char *mode);
FILE *proc_fdopen(int fd, const char *mode);
FILE *proc_freopen(const char *path, const char *mode, FILE *f);
int proc_fclose(FILE *f);
int proc_fileno(FILE *f);

// Other C library functions (proc_libc.c).
void proc_abort(void) __attribute__((noreturn));
void (*proc_signal(int sig, void (*handler)(int)))(int);
int proc_system(const char *command);
char *proc_setlocale(int category, const char *locale);
FILE *proc_tmpfile(void);
char *proc_tmpnam(char *s);

// proc_files.c, for proc_stream.c: resolve path against the calling
// process's current directory into out (PATH_SIZE bytes). Returns 0 or
// -errno.
int proc_resolve(const char *path, char *out);

// proc_files.c, for proc_stream.c: open path into the calling process's
// lowest free fd. Returns the fd and its file (not an extra holder) in
// *file, or -errno.
int proc_open_fd(const char *path, int flags, mode_t mode, file_t **file);

// proc_files.c, for proc_stream.c: the file at fd in the calling process's
// table, or NULL with *err set (-EBADF; -ESRCH for a kernel task, logged
// with call). No extra holder is taken: only the process's own task uses or
// closes its fds, so the file stays open while it uses it.
file_t *proc_file_at(int fd, const char *call, int *err);

// proc_stream.c, for proc_take_leftovers: take rec's streams out (see
// there for forced), and close them.
void proc_take_streams(proc_rec_t *rec, proc_leftovers_t *left, bool forced);
void proc_close_streams(const proc_leftovers_t *left);
