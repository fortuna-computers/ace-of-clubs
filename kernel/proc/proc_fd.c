#include "proc_fd.h"

#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <string.h>

int proc_fd_add(file_t *fds[PROC_FILES_MAX], file_t *f)
{
    return proc_fd_add_from(fds, f, 0);
}

int proc_fd_add_from(file_t *fds[PROC_FILES_MAX], file_t *f, int min)
{
    if (min < 0 || min >= PROC_FILES_MAX)
        return -EINVAL;
    for (int fd = min; fd < PROC_FILES_MAX; fd++) {
        if (fds[fd] == NULL) {
            fds[fd] = f;
            return fd;
        }
    }
    return -EMFILE;
}

file_t *proc_fd_get(file_t *const fds[PROC_FILES_MAX], int fd)
{
    return fd >= 0 && fd < PROC_FILES_MAX ? fds[fd] : NULL;
}

file_t *proc_fd_take(file_t *fds[PROC_FILES_MAX], int fd)
{
    file_t *f = proc_fd_get(fds, fd);
    if (f != NULL)
        fds[fd] = NULL;
    return f;
}

bool proc_fd_mode_flags(const char *mode, int *flags)
{
    if (mode == NULL)
        return false;
    int access, extra;
    switch (mode[0]) {
    case 'r': access = O_RDONLY; extra = 0; break;
    case 'w': access = O_WRONLY; extra = O_CREAT | O_TRUNC; break;
    case 'a': access = O_WRONLY; extra = O_CREAT | O_APPEND; break;
    default: return false;
    }
    for (const char *p = mode + 1; *p != '\0'; p++) {
        if (*p == '+')
            access = O_RDWR;
        else if (*p == 'x' && mode[0] == 'w')
            extra |= O_EXCL;
        else if (*p != 'b')   // binary and text are the same here
            return false;
    }
    *flags = access | extra;
    return true;
}
