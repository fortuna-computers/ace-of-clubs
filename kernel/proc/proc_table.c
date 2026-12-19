#include "proc_table.h"

#include "proc_env.h"

#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

void proc_table_init(proc_table_t *t)
{
    memset(t, 0, sizeof *t);
}

// The next pid after the last one handed out that no slot uses. pids grow
// so a stale pid rarely names a new process; they wrap back to 1.
static int next_pid(proc_table_t *t)
{
    int pid = t->last_pid;
    for (;;) {
        pid = pid == INT_MAX ? 1 : pid + 1;
        if (proc_table_find(t, pid) == NULL)
            return t->last_pid = pid;
    }
}

// argv in one block: argc + 1 pointers (the last NULL), then the strings.
static char **copy_argv(int argc, char *const argv[])
{
    size_t size = ((size_t)argc + 1) * sizeof(char *);
    for (int i = 0; i < argc; i++)
        size += strlen(argv[i]) + 1;
    char **copy = malloc(size);
    if (copy == NULL)
        return NULL;
    char *text = (char *)(copy + argc + 1);
    for (int i = 0; i < argc; i++) {
        size_t len = strlen(argv[i]) + 1;
        memcpy(text, argv[i], len);
        copy[i] = text;
        text += len;
    }
    copy[argc] = NULL;
    return copy;
}

bool proc_table_group_exists(const proc_table_t *t, int pgid)
{
    for (size_t i = 0; i < PROC_MAX; i++)
        if (t->recs[i].used && t->recs[i].info.pgid == pgid)
            return true;
    return false;
}

int proc_table_add(proc_table_t *t, const char *name, int parent, int argc,
                   char *const argv[], int pgid, proc_rec_t **out)
{
    if (name == NULL || argc < 0 || (argc > 0 && argv == NULL) || pgid < PROC_PGID_INHERIT)
        return -EINVAL;
    for (int i = 0; i < argc; i++)
        if (argv[i] == NULL)
            return -EINVAL;
    if (pgid > 0 && !proc_table_group_exists(t, pgid))
        return -EPERM;

    proc_rec_t *rec = NULL;
    for (size_t i = 0; i < PROC_MAX && rec == NULL; i++)
        if (!t->recs[i].used)
            rec = &t->recs[i];
    if (rec == NULL)
        return -EAGAIN;

    // A new process starts in its parent's current directory, with a copy
    // of its environment; the kernel's children start at the root with none.
    const proc_rec_t *parent_rec = proc_table_find(t, parent);
    const char *cwd = parent_rec != NULL ? parent_rec->cwd : "/";
    char **env;
    if (proc_env_copy(parent_rec != NULL ? parent_rec->env : NULL, &env) != 0)
        return -ENOMEM;
    char **copy = copy_argv(argc, argv);
    if (copy == NULL) {
        proc_env_free(env);
        return -ENOMEM;
    }

    memset(rec, 0, sizeof *rec);
    strcpy(rec->cwd, cwd);
    rec->env = env;
    rec->used = true;
    rec->info.pid = next_pid(t);
    if (pgid == PROC_PGID_INHERIT && parent_rec != NULL)
        rec->info.pgid = parent_rec->info.pgid;
    else if (pgid > 0)
        rec->info.pgid = pgid;
    else
        rec->info.pgid = rec->info.pid;
    rec->info.parent = parent;
    strncpy(rec->info.name, name, PROC_NAME_MAX);   // the memset left the '\0'
    rec->info.state = PROC_RUNNING;
    rec->argc = argc;
    rec->argv = copy;
    *out = rec;
    return 0;
}

proc_rec_t *proc_table_find(proc_table_t *t, int pid)
{
    for (size_t i = 0; i < PROC_MAX; i++)
        if (t->recs[i].used && t->recs[i].info.pid == pid)
            return &t->recs[i];
    return NULL;
}

proc_rec_t *proc_table_ended_child(proc_table_t *t, int parent, int pid, bool *found)
{
    *found = false;
    for (size_t i = 0; i < PROC_MAX; i++) {
        proc_rec_t *rec = &t->recs[i];
        if (!rec->used || rec->info.parent != parent || (pid != -1 && rec->info.pid != pid))
            continue;
        *found = true;
        if (rec->info.state != PROC_RUNNING)
            return rec;
    }
    return NULL;
}

proc_rec_t *proc_table_find_task(proc_table_t *t, const void *task)
{
    if (task == NULL)
        return NULL;
    for (size_t i = 0; i < PROC_MAX; i++)
        for (size_t k = 0; t->recs[i].used && k < PROC_THREADS_MAX; k++)
            if (t->recs[i].tasks[k] == task)
                return &t->recs[i];
    return NULL;
}

bool proc_table_end(proc_table_t *t, proc_rec_t *rec, proc_state_t state, int exit_code)
{
    rec->info.state = state;
    rec->info.exit_code = exit_code;
    memset(rec->tasks, 0, sizeof rec->tasks);

    for (size_t i = 0; i < PROC_MAX; i++) {
        proc_rec_t *child = &t->recs[i];
        if (!child->used || child->info.parent != rec->info.pid)
            continue;
        child->info.parent = 0;
        if (child->info.state != PROC_RUNNING)
            proc_table_free(child);
    }

    if (rec->info.parent == 0) {
        proc_table_free(rec);
        return true;
    }
    return false;
}

void proc_table_free(proc_rec_t *rec)
{
    if (rec->modules != NULL && rec->modules_free != NULL)
        rec->modules_free(rec->modules);
    if (rec->image != NULL && rec->image_free != NULL)
        rec->image_free(rec->image);
    free(rec->argv);
    proc_env_free(rec->env);
    memset(rec, 0, sizeof *rec);
}

static int by_pid(const void *a, const void *b)
{
    const proc_info_t *x = a, *y = b;
    return (x->pid > y->pid) - (x->pid < y->pid);
}

size_t proc_table_list(const proc_table_t *t, proc_info_t *out, size_t max)
{
    proc_info_t all[PROC_MAX];
    size_t count = 0;
    for (size_t i = 0; i < PROC_MAX; i++) {
        const proc_rec_t *rec = &t->recs[i];
        if (!rec->used)
            continue;
        proc_info_t *row = &all[count++];
        *row = rec->info;
        row->mem_psram = rec->mem.used[MEM_PSRAM] + rec->image_size;
        row->mem_fast = rec->mem.used[MEM_FAST];
        row->threads = 0;
        for (size_t k = 0; k < PROC_THREADS_MAX; k++)
            row->threads += rec->tasks[k] != NULL;
    }
    qsort(all, count, sizeof all[0], by_pid);
    if (count > max)
        count = max;
    if (count > 0)
        memcpy(out, all, count * sizeof all[0]);
    return count;
}

void proc_table_mem_programs(const proc_table_t *t, size_t out[MEM_KINDS])
{
    for (int k = 0; k < MEM_KINDS; k++)
        out[k] = 0;
    for (size_t i = 0; i < PROC_MAX; i++) {
        const proc_rec_t *rec = &t->recs[i];
        if (!rec->used)
            continue;
        for (int k = 0; k < MEM_KINDS; k++)
            out[k] += mem_list_bytes(&rec->mem, (mem_kind_t)k);
        out[MEM_PSRAM] += rec->image_size;
    }
}
