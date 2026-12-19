// The process table's bookkeeping: slots, pids, argv copies, parents and
// zombies. Plain C with no FreeRTOS, so it runs in host tests; proc.c adds
// the tasks, the locking and the waiting.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "mem.h"
#include "path.h"
#include "proc.h"

typedef struct file file_t;                  // file.h
typedef struct proc_stream proc_stream_t;   // proc_stream.c
typedef struct proc_module proc_module_t;   // proc_dl.c

// A CPU fault that ended the process (proc_fault.c): what the exception
// handler saw, reported by the process itself afterwards.
#define PROC_FAULT_FRAMES 8
typedef struct {
    int cause;        // the CPU's EXCCAUSE
    uintptr_t addr;   // EXCVADDR: the address it could not use
    uintptr_t pc[PROC_FAULT_FRAMES];   // pc[0] the faulting instruction, then its callers
    int frames;       // how many of pc are set
} proc_fault_t;

// pthread keys (thread-specific data) a process may create.
#define PROC_KEYS_MAX 8

// Longest dlerror() message, with its terminating NUL.
#define PROC_DL_ERROR_SIZE 128

typedef struct {
    bool used;
    proc_info_t info;
    int argc;
    char **argv;       // one malloc'd block: pointers, then the strings
    bool kill_asked;   // proc_kill() asked it to stop
    int kill_code;     // exit code proc_kill() asked for
    bool exiting;      // ending: stopping its other threads, then closing its streams
    void *exit_task;   // the task ending it (the others vanish at their next check)
    bool pipe_broken;  // its output at exit hit a pipe no one reads
    void *tasks[PROC_THREADS_MAX];   // its threads' FreeRTOS tasks (opaque here), NULL when free
    void *image;       // the loaded program, or NULL for a built-in entry
    void (*image_free)(void *image);   // frees image along with the slot
    size_t image_size;   // bytes of image and its modules in PSRAM
    proc_module_t *modules;   // modules it loaded with dlopen (proc_dl.c)
    void (*modules_free)(proc_module_t *modules);   // frees them along with the slot, before image
    bool key_used[PROC_KEYS_MAX];               // its pthread keys (proc_thread.c)
    void (*key_destructor[PROC_KEYS_MAX])(void *);
    char dl_error[PROC_DL_ERROR_SIZE];   // the message dlerror() returns next
    bool dl_error_set;
    proc_fault_t fault;   // set when a CPU fault ends it
    mem_list_t mem;      // its malloc blocks, freed when it ends
    char cwd[PATH_SIZE];   // current directory, absolute
    char **env;            // its environment (proc_env.h), copied from its parent's
    char ***environ_var;   // its program's `environ` variable, kept pointing at env; NULL for a built-in
    struct proc_use *in_use;   // references its threads' calls hold (proc_own.h)
    file_t *fds[PROC_FILES_MAX];   // its fd table (proc_fd.h), NULL when free
    proc_stream_t *streams[PROC_FILES_MAX];   // its stdio streams, NULL when free
    void *netdb;   // gethostbyname's and inet_ntoa's buffer (proc_netdb.c), its own memory
} proc_rec_t;

typedef struct {
    proc_rec_t recs[PROC_MAX];
    int last_pid;
} proc_table_t;

void proc_table_init(proc_table_t *t);

// Take a free slot for a new running process with a fresh pid, a copy of
// argv, and its parent's current directory and environment ("/" and an
// empty one for the kernel's children). Its group is pgid
// (PROC_PGID_INHERIT: the parent's, or a new one for the kernel's
// children; PROC_PGID_NEW: a new one, named after its pid; > 0: an existing
// group, zombies included). Returns 0 and the record in *out, or -EAGAIN
// (table full), -EINVAL (NULL name, argc < 0, NULL argv or argv[i], pgid <
// -1), -EPERM (no such group), -ENOMEM.
int proc_table_add(proc_table_t *t, const char *name, int parent, int argc,
                   char *const argv[], int pgid, proc_rec_t **out);

// True when a process is in group pgid. Zombies count, as on Unix: in
// `a | b`, a may end before the shell starts b in its group.
bool proc_table_group_exists(const proc_table_t *t, int pgid);

// The record of pid (running or zombie), or NULL.
proc_rec_t *proc_table_find(proc_table_t *t, int pid);

// For waiting: a child of parent that has ended (a zombie), with pid pid,
// or any pid for -1. Returns it, or NULL; *found says whether parent has
// such a child at all, ended or not.
proc_rec_t *proc_table_ended_child(proc_table_t *t, int parent, int pid, bool *found);

// The record with task among its threads' tasks, or NULL.
proc_rec_t *proc_table_find_task(proc_table_t *t, const void *task);

// Mark rec ended (state PROC_EXITED or PROC_KILLED). Its children pass to
// the kernel (pid 0), and those already ended are freed. rec itself is freed
// when its parent is the kernel. Returns true when rec was freed.
bool proc_table_end(proc_table_t *t, proc_rec_t *rec, proc_state_t state, int exit_code);

// Release rec's slot, its argv copy, its environment, its modules
// (modules_free) and its image (image_free).
void proc_table_free(proc_rec_t *rec);

// Copy up to max rows into out, sorted by pid, with each one's memory use
// (mem and image_size). Returns how many.
size_t proc_table_list(const proc_table_t *t, proc_info_t *out, size_t max);

// What every process in the table holds of each kind of RAM: its malloc
// blocks with their headers, plus its image and modules for MEM_PSRAM.
// Ended processes not yet reaped count: their image is still loaded.
void proc_table_mem_programs(const proc_table_t *t, size_t out[MEM_KINDS]);
