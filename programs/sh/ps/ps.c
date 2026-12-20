// ps: list the processes (task 18.6.1; ace_proc_list in <ace/proc.h>).
//
//   ps
#include <stdio.h>
#include <stdlib.h>

#include <ace/proc.h>

#include "ps_format.h"

#define MAX_PROCS 16   // the most that exist at once

static int by_pid(const void *a, const void *b)
{
    return ((const ace_proc_info_t *)a)->pid - ((const ace_proc_info_t *)b)->pid;
}

int main(int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        fprintf(stderr, "usage: ps\n");
        return 1;
    }
    ace_proc_info_t procs[MAX_PROCS];
    int n = ace_proc_list(procs, MAX_PROCS);
    if (n < 0) {
        perror("ps");
        return 1;
    }
    qsort(procs, (size_t)n, sizeof procs[0], by_pid);
    char line[96];
    ps_format_header(line, sizeof line);
    puts(line);
    for (int i = 0; i < n; i++) {
        ps_format_row(&procs[i], line, sizeof line);
        puts(line);
    }
    return 0;
}
