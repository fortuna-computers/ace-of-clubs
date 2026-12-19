// What a process owns besides its task: memory (proc_mem.c), its fd table
// and current directory (proc_files.c) and its stdio streams
// (proc_stream.c). Private to the proc module.
//
// Programs reach the functions below through sdk/symbols.txt (malloc
// means proc_malloc, and so on); they are not part of proc.h. They behave
// like the C library's: -1 or NULL with errno set on failure.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <dirent.h>
#include <grp.h>
#include <pwd.h>
#include <stdio.h>
#include <sys/stat.h>
#include <sys/types.h>

#include "loader.h"
#include "proc_table.h"

typedef struct tty tty_t;

// proc.c: lock the table and find the calling process's record (NULL for a
// kernel task). Every call needs a proc_unlock().
proc_rec_t *proc_lock_self(void);
void proc_unlock(void);

// proc.c: whether a process (zombies included) is in group pgid. Called with the lock
// held.
bool proc_group_exists_locked(int pgid);

// proc.c, for ace_mem_parts: what all processes hold of each kind of RAM
// (proc_table_mem_programs) and their threads' stacks, by where each stack
// went. Takes the lock.
void proc_mem_totals(size_t programs[MEM_KINDS], size_t stacks[MEM_KINDS]);

// proc.c, called before every terminal and pipe read and write
// (file_set_wait_check).
// It ends the calling process if proc_kill() asked it to stop, and returns
// false when the process is already closing its streams after a kill, so
// its leftover output is dropped.
bool proc_io_check(void);

// proc.c, for the shutdown (proc_shutdown.c): refuse every spawn from now
// on, ask every running process but except (0: none) to stop with
// exit_code, init included, and wait for them as proc_kill_group does.
// Called from a kernel task.
void proc_end_all(int except, int exit_code);

// proc.c, called when a write to a pipe got -EPIPE: ends the calling
// process with PROC_EXIT_PIPE, as SIGPIPE would on Unix. Returns (and the
// write fails with EPIPE) for a kernel task, or while the process is
// already exiting; a process that was exiting normally then ends with
// PROC_EXIT_PIPE too.
void proc_pipe_broken(void);

// proc_stream.c: make files[0..2] rec's fds 0, 1 and 2, taking over one
// holder of each, and put stdin, stdout, stderr on them
// (rec->streams[0..2]): on a terminal stdout is line-buffered, elsewhere
// fully; stderr is unbuffered. Called with the lock held, before the
// process runs. Returns false when memory runs out; the three holders are
// then let go of.
bool proc_stdio_open(proc_rec_t *rec, file_t *files[3]);

// proc_stream.c: make rec's standard streams the calling task's stdin,
// stdout and stderr. Called by the process's own task as it starts.
void proc_stdio_use(proc_rec_t *rec);

// References held by calls of killed threads (see proc_use_detach).
#define PROC_USE_MAX 16
typedef struct {
    file_t *files[PROC_USE_MAX];
    size_t count;
} proc_use_drop_t;

// What the kernel took back from an ended process.
typedef struct {
    int pid;          // the ended process (0: none), for its synthesizer notes
    size_t blocks;    // malloc blocks it never freed
    size_t bytes;
    proc_stream_t *streams[PROC_FILES_MAX];   // streams to close (flushing them)
    size_t stream_count;
    file_t *files[PROC_FILES_MAX];   // its fds' files, to let go of after the streams
    size_t file_count;
    proc_use_drop_t uses;            // references its killed threads' calls held
} proc_leftovers_t;

// Free rec's memory and take its streams and fds out of the record; they
// are closed with proc_close_leftovers, outside the table lock (closing can
// block on the SD card). Called with the lock held, once its program no
// longer runs (all its threads are gone). forced: its threads were deleted
// where they stood, so its stdin, stdout and stderr are cut off their files
// before closing (what their buffers hold is dropped).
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
int proc_fstat(int fd, struct stat *st);
int proc_ftruncate(int fd, off_t length);
int proc_fsync(int fd);
char *proc_realpath(const char *path, char *resolved);
int proc_pipe(int fds[2]);
// Put a and b on the calling process's two lowest free fds (fds[0], fds[1]),
// taking over one holder of each. On failure (-EMFILE, -ESRCH) both are
// closed. proc_pipe's and proc_openpty's last step.
int proc_fd_add_two(file_t *a, file_t *b, int fds[2], const char *call);
int proc_fcntl(int fd, int cmd, ...);
int proc_dup(int fd);
int proc_dup2(int fd, int fd2);
int proc_libc_chdir(const char *path);
char *proc_libc_getcwd(char *buf, size_t size);
int proc_remove(const char *path);
int proc_rename(const char *from, const char *to);
int proc_stat(const char *path, struct stat *st);
int proc_access(const char *path, int mode);

// Changing the tree, the *at calls on directory fds, and the Unix metadata
// FAT has no room for (proc_paths.c).
int proc_mkdir(const char *path, mode_t mode);
int proc_rmdir(const char *path);
int proc_unlink(const char *path);
int proc_creat(const char *path, mode_t mode);
int proc_openat(int dirfd, const char *path, int flags, ...);
int proc_fstatat(int dirfd, const char *path, struct stat *st, int flags);
int proc_faccessat(int dirfd, const char *path, int mode, int flags);
int proc_unlinkat(int dirfd, const char *path, int flags);
int proc_utimensat(int dirfd, const char *path, const struct timespec times[2], int flags);
mode_t proc_umask(mode_t mask);
int proc_chmod(const char *path, mode_t mode);
int proc_fchmodat(int dirfd, const char *path, mode_t mode, int flags);
int proc_chown(const char *path, uid_t uid, gid_t gid);
int proc_lchown(const char *path, uid_t uid, gid_t gid);
int proc_symlink(const char *target, const char *path);
int proc_mknod(const char *path, mode_t mode, dev_t dev);

// Directories (proc_dir.c). A DIR is tracked memory holding the listing, so
// a program that never closes it loses nothing.
DIR *proc_opendir(const char *path);
DIR *proc_fdopendir(int fd);   // the DIR takes fd over: closedir closes it
struct dirent *proc_readdir(DIR *dir);
int proc_closedir(DIR *dir);
int proc_lstat(const char *path, struct stat *st);
ssize_t proc_readlink(const char *path, char *buf, size_t size);
struct passwd *proc_getpwuid(uid_t uid);
struct group *proc_getgrgid(gid_t gid);
struct passwd *proc_getpwnam(const char *name);
struct group *proc_getgrnam(const char *name);

// Starting and waiting for processes (proc_spawn.c). The posix_spawn
// family's types are newlib's opaque pointers, declared in <spawn.h>.
pid_t proc_libc_waitpid(pid_t pid, int *status, int options);
pid_t proc_getpid(void);
int proc_libc_kill(pid_t pid, int sig);   // proc_kill.c
int proc_tcsetpgrp(int fd, pid_t pgid);
pid_t proc_tcgetpgrp(int fd);
tty_t *proc_tty_at(int fd, const char *call);   // the terminal at fd; NULL with errno set

// The terminal's mode for programs (proc_termios.c): termios subset.
struct termios;
int proc_tcgetattr(int fd, struct termios *t);
int proc_tcsetattr(int fd, int action, const struct termios *t);
int proc_ioctl(int fd, unsigned long request, ...);   // TIOCGWINSZ/TIOCSWINSZ, FIONBIO, FIONREAD
struct winsize;
int proc_openpty(int *master, int *slave, char *name, const struct termios *t,
                 const struct winsize *ws);

// The environment (proc_libc.c), the calling process's own.
char *proc_getenv(const char *name);
int proc_setenv(const char *name, const char *value, int overwrite);
int proc_unsetenv(const char *name);
int proc_putenv(char *string);

// stdio streams on fds (proc_stream.c).
FILE *proc_fopen(const char *path, const char *mode);
FILE *proc_fdopen(int fd, const char *mode);
FILE *proc_fmemopen(void *buf, size_t size, const char *mode);
FILE *proc_tmpfile(void);
FILE *proc_freopen(const char *path, const char *mode, FILE *f);
int proc_fclose(FILE *f);
int proc_fileno(FILE *f);

// Other C library functions (proc_libc.c).
void proc_abort(void) __attribute__((noreturn));
void (*proc_signal(int sig, void (*handler)(int)))(int);
char *proc_setlocale(int category, const char *locale);
char *proc_tmpnam(char *s);
void proc_perror(const char *s);
int proc_clock_settime(clockid_t id, const struct timespec *ts);
clock_t proc_clock(void);
long proc_sysconf(int name);
unsigned proc_sleep(unsigned seconds);
int proc_usleep(useconds_t us);
int proc_nanosleep(const struct timespec *request, struct timespec *remaining);
int proc_getentropy(void *buf, size_t len);

// dlfcn.h: modules loaded into the calling process (proc_dl.c).
void *proc_dlopen(const char *path, int mode);
void *proc_dlsym(void *handle, const char *name);
int proc_dlclose(void *handle);
char *proc_dlerror(void);

// proc_dl.c: whether addr is in the code of one of the modules in list;
// if so, *path gets the module's path and *elf_addr the address in its
// file (either may be NULL). Only reads: safe in a CPU exception handler.
bool proc_dl_code_address(const proc_module_t *list, uintptr_t addr, const char **path,
                          uintptr_t *elf_addr);

// proc.c, for the CPU fault handler (proc_fault.c), which runs in
// exception context and so takes no lock: the calling task's record (NULL
// for a kernel task), and in *sp a stack pointer from which the process
// can run its own ending (near the top of its stack, below its first frame).
proc_rec_t *proc_fault_self(uintptr_t *sp);

// proc.c: the calling process ends after a CPU fault, killed with code.
void proc_end_fault(int code) __attribute__((noreturn));

// proc_fault.c: install the CPU fault handler on both cores. Once, from
// proc_init().
void proc_fault_init(void);

// The command-line length programs are told (sysconf(_SC_ARG_MAX)).
#define PROC_ARG_MAX 16384

// proc_files.c, for proc_stream.c: resolve path against the calling
// process's current directory into out (PATH_SIZE bytes). Returns 0 or
// -errno.
int proc_resolve(const char *path, char *out);

// proc_files.c, for proc_stream.c: open path into the calling process's
// lowest free fd. Returns the fd and its file (not an extra holder) in
// *file, or -errno. A directory opens (read-only) as a directory file.
int proc_open_fd(const char *path, int flags, mode_t mode, file_t **file);

// proc_files.c: proc_open_fd on a path already resolved (absolute).
int proc_open_full(const char *full, int flags, mode_t mode, file_t **file);

// proc_files.c: stat an absolute path, the mount points included, with
// st_dev and st_ino made up from the path (FAT has no inodes). 0 or -errno.
int proc_stat_full(const char *full, struct stat *st);

// proc_files.c: access() on an absolute path. R_OK always passes; W_OK
// fails on read-only volumes (-EROFS) and read-only files (-EACCES); X_OK
// fails on a file without the execute bit (-EACCES). 0 or -errno.
int proc_access_full(const char *full, int mode);

// A file a syscall is using (16.9). Closing an fd while another thread is
// blocked in a call on it must not free the file under that call: the call
// holds its own reference, kept in a node on its stack and linked into the
// process's in_use list, so that whoever deletes the task from outside
// (stop_other_threads, force_stop) can let go of it. Declare the node with
// PROC_USE (it releases itself when the scope ends) and pass it to
// proc_file_at.
typedef struct proc_use {
    file_t *file;          // the reference held, NULL when none
    void *task;            // the FreeRTOS task whose call holds it
    proc_rec_t *rec;
    struct proc_use *next;
} proc_use_t;
void proc_use_release(proc_use_t *use);
#define PROC_USE proc_use_t __attribute__((cleanup(proc_use_release)))

// proc_files.c: the file at fd in the calling process's table, with a
// reference held in *use until it is released; NULL with *err set (-EBADF;
// -ESRCH for a kernel task, logged with call).
file_t *proc_file_at(int fd, const char *call, int *err, proc_use_t *use);

// The same without a reference, for what outlives the fd anyway (a TTY) or is
// tied to it (a stdio stream on the fd).
file_t *proc_file_peek(int fd, const char *call, int *err);

// References of tasks that are about to be deleted from outside: taken out of
// rec's in_use list (task NULL: every task's) into drop, to be closed with
// proc_use_drop_close after the lock is given back. Called with the lock held,
// the tasks suspended, before they are deleted (the nodes live on their stacks).
void proc_use_detach(proc_rec_t *rec, void *task, proc_use_drop_t *drop);
void proc_use_drop_close(const proc_use_drop_t *drop);

// proc_stream.c, for dup2: rec's streams on fd whose file is old (the one
// fd held) go on to now, as streams on Unix write through their fd. Their
// holders of old go into released (to let go of after unlocking); returns
// how many. Called with the lock held.
size_t proc_streams_follow(proc_rec_t *rec, int fd, file_t *old, file_t *now,
                           file_t *released[PROC_FILES_MAX]);

// proc_stream.c, for proc_take_leftovers: take rec's streams out (see
// there for forced), and close them.
void proc_take_streams(proc_rec_t *rec, proc_leftovers_t *left, bool forced);
// Gives back the stream locks the calling thread holds (it is about to
// vanish inside a stdio call), so the process's end can close those streams.
void proc_release_stream_locks(proc_rec_t *rec);
void proc_close_streams(const proc_leftovers_t *left);

// Threads (proc_thread.c), mutexes and condition variables (proc_sync.c),
// C11 <threads.h> (proc_c11.c). pthread calls return an errno value.
#include <pthread.h>
int proc_pthread_create(pthread_t *thread, const pthread_attr_t *attr,
                        void *(*start)(void *), void *arg);
int proc_pthread_join(pthread_t thread, void **result);
int proc_pthread_detach(pthread_t thread);
pthread_t proc_pthread_self(void);
int proc_pthread_once(pthread_once_t *once, void (*init)(void));
int proc_pthread_key_create(pthread_key_t *key, void (*destructor)(void *));
int proc_pthread_key_delete(pthread_key_t key);
void *proc_pthread_getspecific(pthread_key_t key);
int proc_pthread_setspecific(pthread_key_t key, const void *value);
int proc_pthread_mutexattr_init(pthread_mutexattr_t *attr);
int proc_pthread_mutexattr_settype(pthread_mutexattr_t *attr, int type);
int proc_pthread_mutex_init(pthread_mutex_t *handle, const pthread_mutexattr_t *attr);
int proc_pthread_mutex_destroy(pthread_mutex_t *handle);
int proc_pthread_mutex_lock(pthread_mutex_t *handle);
int proc_pthread_mutex_trylock(pthread_mutex_t *handle);
int proc_pthread_mutex_timedlock(pthread_mutex_t *handle, const struct timespec *abstime);
int proc_pthread_mutex_unlock(pthread_mutex_t *handle);
int proc_pthread_cond_init(pthread_cond_t *handle, const pthread_condattr_t *attr);
int proc_pthread_cond_destroy(pthread_cond_t *handle);
int proc_pthread_cond_signal(pthread_cond_t *handle);
int proc_pthread_cond_broadcast(pthread_cond_t *handle);
int proc_pthread_cond_wait(pthread_cond_t *handle, pthread_mutex_t *mutex);
int proc_pthread_cond_timedwait(pthread_cond_t *handle, pthread_mutex_t *mutex,
                                const struct timespec *abstime);
int proc_pthread_equal(pthread_t a, pthread_t b);
int proc_sched_yield(void);
int proc_pthread_attr_init(pthread_attr_t *attr);
int proc_pthread_attr_destroy(pthread_attr_t *attr);
int proc_pthread_attr_setstacksize(pthread_attr_t *attr, size_t size);
int proc_pthread_attr_getstacksize(const pthread_attr_t *attr, size_t *size);
int proc_pthread_attr_setdetachstate(pthread_attr_t *attr, int state);
int proc_pthread_attr_getdetachstate(const pthread_attr_t *attr, int *state);
int proc_pthread_mutexattr_destroy(pthread_mutexattr_t *attr);
int proc_pthread_mutexattr_gettype(const pthread_mutexattr_t *attr, int *type);
int proc_pthread_condattr_init(pthread_condattr_t *attr);
int proc_pthread_condattr_destroy(pthread_condattr_t *attr);
int proc_pthread_notsup(void);   // cancellation, pthread_kill, scheduling: ENOTSUP
