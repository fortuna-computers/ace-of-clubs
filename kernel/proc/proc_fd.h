// A process's fd table and fopen modes: plain C bookkeeping with no
// FreeRTOS, so it runs in host tests. proc_files.c and proc_stream.c use it
// under the table lock.
#pragma once

#include <stdbool.h>

#include "proc.h"

typedef struct file file_t;   // file.h

// Put f in the lowest free fd. Returns the fd, or -EMFILE when all
// PROC_FILES_MAX are taken.
int proc_fd_add(file_t *fds[PROC_FILES_MAX], file_t *f);

// Put f in the lowest free fd at or above min (fcntl's F_DUPFD). Returns
// the fd, -EINVAL when min is outside 0..PROC_FILES_MAX-1, or -EMFILE.
int proc_fd_add_from(file_t *fds[PROC_FILES_MAX], file_t *f, int min);

// The file at fd, or NULL when fd is not open (or out of range).
file_t *proc_fd_get(file_t *const fds[PROC_FILES_MAX], int fd);

// Take fd out of the table: returns its file (the caller closes it), or
// NULL when fd is not open.
file_t *proc_fd_take(file_t *fds[PROC_FILES_MAX], int fd);

// Turn an fopen() mode ("r", "w+", "ab", "wx"...) into open() flags.
// False for anything else.
bool proc_fd_mode_flags(const char *mode, int *flags);
