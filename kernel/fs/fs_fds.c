#include "fs_fds.h"

#include <stdio.h>
#include <string.h>

size_t fs_fds_find(const char *dump, const char *prefix, int *fds, size_t max)
{
    size_t found = 0;
    for (const char *line = dump; *line != '\0';) {
        char path[16];
        unsigned app_fd, driver_fd;
        if (sscanf(line, "(%15[^)]) - 0x%x - 0x%x", path, &app_fd, &driver_fd) == 3 &&
            strcmp(path, prefix) == 0) {
            if (found < max)
                fds[found] = (int)app_fd;
            found++;
        }
        const char *end = strchr(line, '\n');
        if (end == NULL)
            break;
        line = end + 1;
    }
    return found;
}
