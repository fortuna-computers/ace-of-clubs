// Ace of Clubs: processes (DECISIONS 2026-12-05, "Kernel functions for
// programs"). Stopping one is the standard kill() in <signal.h>.
#pragma once

#include <stddef.h>

#define ACE_PROC_NAME_MAX 15   // longer names are cut

// Where a process is in its life.
#define ACE_PROC_RUNNING 0
#define ACE_PROC_EXITED  1   // ended by itself; its parent has not waited yet
#define ACE_PROC_KILLED  2   // ended by kill() or Ctrl-C; not waited for yet

// One process, as `ps` shows it.
typedef struct {
    int pid;
    int parent;                       // 0: the kernel
    int pgid;                         // its process group (Ctrl-C stops a whole group)
    char name[ACE_PROC_NAME_MAX + 1];
    int state;                        // ACE_PROC_RUNNING...
    int exit_code;                    // once it has ended
    size_t mem_psram;                 // bytes in PSRAM: its malloc blocks and code
    size_t mem_fast;                  // bytes in internal RAM: its ace_malloc_fast blocks
    int threads;                      // its running threads, main's included (0 once ended)
} ace_proc_info_t;

// Fill out[] with up to max processes, ended ones not yet waited for
// included, and return how many. At most 16 exist at once.
int ace_proc_list(ace_proc_info_t *out, int max);
