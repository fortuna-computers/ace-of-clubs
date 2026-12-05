// The process table's bookkeeping: slots, pids, argv copies, parents and
// zombies. Plain C with no FreeRTOS, so it runs in host tests; proc.c adds
// the tasks, the locking and the waiting.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "mem.h"
#include "path.h"
#include "proc.h"

typedef struct file file_t;                  // file.h
typedef struct proc_stream proc_stream_t;   // proc_stream.c

typedef struct {
    bool used;
    proc_info_t info;
    int argc;
    char **argv;       // one malloc'd block: pointers, then the strings
    bool kill_asked;   // proc_kill() asked it to stop
    int kill_code;     // exit code proc_kill() asked for
    bool exiting;      // proc_exit() is closing its streams
    bool pipe_broken;  // its output at exit hit a pipe no one reads
    void *task;        // the FreeRTOS task (opaque here)
    void *image;       // the loaded program, or NULL for a built-in entry
    void (*image_free)(void *image);   // frees image along with the slot
    size_t image_size;   // bytes of image in PSRAM
    mem_list_t mem;      // its malloc blocks, freed when it ends
    char cwd[PATH_SIZE];   // current directory, absolute
    file_t *fds[PROC_FILES_MAX];   // its fd table (proc_fd.h), NULL when free
    proc_stream_t *streams[PROC_FILES_MAX];   // its stdio streams, NULL when free
} proc_rec_t;

typedef struct {
    proc_rec_t recs[PROC_MAX];
    int last_pid;
} proc_table_t;

void proc_table_init(proc_table_t *t);

// Take a free slot for a new running process with a fresh pid, a copy of
// argv and its parent's current directory ("/" for the kernel's children). Returns 0 and the record in *out, or -EAGAIN (table full), -EINVAL
// (NULL name, argc < 0, NULL argv or argv[i]), -ENOMEM.
int proc_table_add(proc_table_t *t, const char *name, int parent, int argc,
                   char *const argv[], proc_rec_t **out);

// The record of pid (running or zombie), or NULL.
proc_rec_t *proc_table_find(proc_table_t *t, int pid);

// The record whose task is task, or NULL.
proc_rec_t *proc_table_find_task(proc_table_t *t, const void *task);

// Mark rec ended (state PROC_EXITED or PROC_KILLED). Its children pass to
// the kernel (pid 0), and those already ended are freed. rec itself is freed
// when its parent is the kernel. Returns true when rec was freed.
bool proc_table_end(proc_table_t *t, proc_rec_t *rec, proc_state_t state, int exit_code);

// Release rec's slot, its argv copy and its image (image_free).
void proc_table_free(proc_rec_t *rec);

// Copy up to max rows into out, sorted by pid, with each one's memory use
// (mem and image_size). Returns how many.
size_t proc_table_list(const proc_table_t *t, proc_info_t *out, size_t max);
