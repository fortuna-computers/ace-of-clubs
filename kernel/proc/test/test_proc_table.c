// Host unit tests for the process table's bookkeeping (proc_table.c).
// Run with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mem_raw.h"
#include "proc_env.h"
#include "proc_table.h"

// mem.c's raw allocator: plain malloc.
void *mem_raw_alloc(mem_kind_t kind, size_t size)
{
    (void)kind;
    return malloc(size);
}

void mem_raw_free(void *ptr)
{
    free(ptr);
}

bool mem_raw_in_heap(const void *ptr, size_t size)
{
    (void)ptr;
    (void)size;
    return true;
}

static proc_table_t t;

static proc_rec_t *add(const char *name, int parent)
{
    proc_rec_t *rec;
    char *argv[] = { (char *)name };
    assert(proc_table_add(&t, name, parent, 1, argv, PROC_PGID_INHERIT, &rec) == 0);
    return rec;
}

static void test_pids_grow_from_one(void)
{
    proc_table_init(&t);
    assert(add("a", 0)->info.pid == 1);
    assert(add("b", 1)->info.pid == 2);
    proc_rec_t *c = add("c", 1);
    assert(c->info.pid == 3);
    proc_table_free(c);
    assert(add("d", 1)->info.pid == 4);   // a freed pid is not handed out again soon
}

static void test_pids_wrap_and_skip_used(void)
{
    proc_table_init(&t);
    add("one", 0);                 // pid 1
    t.last_pid = INT_MAX - 1;
    assert(add("max", 0)->info.pid == INT_MAX);
    assert(add("wrapped", 0)->info.pid == 2);   // 1 is in use
}

static void test_argv_is_copied_and_ends_with_null(void)
{
    proc_table_init(&t);
    char a0[] = "hello", a1[] = "big world", a2[] = "";
    char *argv[] = { a0, a1, a2 };
    proc_rec_t *rec;
    assert(proc_table_add(&t, "hello", 0, 3, argv, PROC_PGID_INHERIT, &rec) == 0);
    a1[0] = 'X';   // the caller's buffers can change afterwards
    assert(rec->argc == 3);
    assert(strcmp(rec->argv[0], "hello") == 0);
    assert(strcmp(rec->argv[1], "big world") == 0);
    assert(strcmp(rec->argv[2], "") == 0);
    assert(rec->argv[3] == NULL);
}

static void test_no_arguments(void)
{
    proc_table_init(&t);
    proc_rec_t *rec;
    assert(proc_table_add(&t, "kshell", 0, 0, NULL, PROC_PGID_INHERIT, &rec) == 0);
    assert(rec->argc == 0 && rec->argv[0] == NULL);
}

static void test_bad_arguments(void)
{
    proc_table_init(&t);
    proc_rec_t *rec;
    char *argv[] = { "x", NULL };
    assert(proc_table_add(&t, NULL, 0, 0, NULL, PROC_PGID_INHERIT, &rec) == -EINVAL);
    assert(proc_table_add(&t, "x", 0, -1, NULL, PROC_PGID_INHERIT, &rec) == -EINVAL);
    assert(proc_table_add(&t, "x", 0, 1, NULL, PROC_PGID_INHERIT, &rec) == -EINVAL);
    assert(proc_table_add(&t, "x", 0, 2, argv, PROC_PGID_INHERIT, &rec) == -EINVAL);
}

static void test_long_name_is_cut(void)
{
    proc_table_init(&t);
    proc_rec_t *rec = add("a_very_long_program_name", 0);
    assert(strlen(rec->info.name) == PROC_NAME_MAX);
    assert(strncmp(rec->info.name, "a_very_long_pro", PROC_NAME_MAX) == 0);
}

static void test_full_table(void)
{
    proc_table_init(&t);
    for (int i = 0; i < PROC_MAX; i++)
        add("p", 0);
    proc_rec_t *rec;
    assert(proc_table_add(&t, "extra", 0, 0, NULL, PROC_PGID_INHERIT, &rec) == -EAGAIN);
    proc_table_free(proc_table_find(&t, 5));
    assert(proc_table_add(&t, "extra", 0, 0, NULL, PROC_PGID_INHERIT, &rec) == 0);
}

static void test_child_of_a_process_stays_a_zombie(void)
{
    proc_table_init(&t);
    proc_rec_t *shell = add("shell", 0);
    proc_rec_t *child = add("child", shell->info.pid);
    int pid = child->info.pid;
    assert(!proc_table_end(&t, child, PROC_EXITED, 3));
    proc_rec_t *zombie = proc_table_find(&t, pid);
    assert(zombie != NULL);
    assert(zombie->info.state == PROC_EXITED && zombie->info.exit_code == 3);
}

static void test_child_of_the_kernel_is_freed_at_once(void)
{
    proc_table_init(&t);
    proc_rec_t *rec = add("daemon", 0);
    int pid = rec->info.pid;
    assert(proc_table_end(&t, rec, PROC_KILLED, PROC_EXIT_KILLED));
    assert(proc_table_find(&t, pid) == NULL);
}

static void test_orphans_pass_to_the_kernel(void)
{
    proc_table_init(&t);
    proc_rec_t *shell = add("shell", 0);
    proc_rec_t *parent = add("parent", shell->info.pid);
    int parent_pid = parent->info.pid;
    proc_rec_t *running = add("running", parent_pid);
    proc_rec_t *zombie = add("zombie", parent_pid);
    int running_pid = running->info.pid, zombie_pid = zombie->info.pid;
    assert(!proc_table_end(&t, zombie, PROC_EXITED, 0));   // parent never waits

    assert(!proc_table_end(&t, parent, PROC_EXITED, 0));
    assert(proc_table_find(&t, zombie_pid) == NULL);       // reaped with its parent gone
    running = proc_table_find(&t, running_pid);
    assert(running != NULL && running->info.parent == 0);
    assert(proc_table_end(&t, running, PROC_EXITED, 0));   // freed when it ends
    assert(proc_table_find(&t, parent_pid) != NULL);       // the shell still waits for it
}

static void test_find_task(void)
{
    proc_table_init(&t);
    int task_a, task_b, thread_a;
    proc_rec_t *a = add("a", 0);
    a->tasks[0] = &task_a;
    a->tasks[3] = &thread_a;   // a thread: any slot
    assert(proc_table_find_task(&t, &task_a) == a);
    assert(proc_table_find_task(&t, &thread_a) == a);
    assert(proc_table_find_task(&t, &task_b) == NULL);
    assert(proc_table_find_task(&t, NULL) == NULL);   // free slots have no task
}

static void test_list_counts_threads_and_end_clears_them(void)
{
    proc_table_init(&t);
    int main_task, worker;
    proc_rec_t *a = add("a", 0);
    proc_rec_t *b = add("b", a->info.pid);
    b->tasks[0] = &main_task;
    b->tasks[5] = &worker;
    proc_info_t rows[PROC_MAX];
    assert(proc_table_list(&t, rows, PROC_MAX) == 2);
    assert(rows[0].threads == 0 && rows[1].threads == 2);
    assert(!proc_table_end(&t, b, PROC_EXITED, 0));   // a zombie: its parent waits
    assert(proc_table_list(&t, rows, PROC_MAX) == 2);
    assert(rows[1].threads == 0);
    assert(proc_table_find_task(&t, &worker) == NULL);
}

static void test_list_is_sorted_by_pid(void)
{
    proc_table_init(&t);
    add("a", 0);
    add("b", 0);
    add("c", 0);
    proc_table_free(proc_table_find(&t, 1));
    add("d", 0);   // pid 4 lands in slot 0
    proc_info_t rows[PROC_MAX];
    assert(proc_table_list(&t, rows, PROC_MAX) == 3);
    assert(rows[0].pid == 2 && rows[1].pid == 3 && rows[2].pid == 4);
    assert(strcmp(rows[2].name, "d") == 0);
    assert(proc_table_list(&t, rows, 2) == 2);
    assert(proc_table_list(&t, NULL, 0) == 0);
}

static void test_list_shows_memory_use(void)
{
    proc_table_init(&t);
    proc_rec_t *a = add("a", 0);
    a->image_size = 1000;
    a->mem.used[MEM_PSRAM] = 24;
    a->mem.used[MEM_FAST] = 8;
    add("b", 0);   // built-in entry: no image, nothing allocated
    proc_info_t rows[PROC_MAX];
    assert(proc_table_list(&t, rows, PROC_MAX) == 2);
    assert(rows[0].mem_psram == 1024 && rows[0].mem_fast == 8);
    assert(rows[1].mem_psram == 0 && rows[1].mem_fast == 0);
}

// Programs' memory for ace_mem_parts: blocks with headers, images in PSRAM,
// zombies included.
static void test_mem_programs(void)
{
    proc_table_init(&t);
    proc_rec_t *a = add("a", 0);
    proc_rec_t *b = add("b", 0);
    void *a1 = mem_alloc(&a->mem, MEM_PSRAM, 100);
    void *a2 = mem_alloc(&a->mem, MEM_FAST, 40);
    void *b1 = mem_alloc(&b->mem, MEM_PSRAM, 1000);
    assert(a1 != NULL && a2 != NULL && b1 != NULL);
    a->image_size = 5000;
    size_t want_psram = mem_list_bytes(&a->mem, MEM_PSRAM) + mem_list_bytes(&b->mem, MEM_PSRAM) + 5000;
    assert(want_psram > 6100);   // headers count
    size_t got[MEM_KINDS];
    proc_table_mem_programs(&t, got);
    assert(got[MEM_PSRAM] == want_psram);
    assert(got[MEM_FAST] == mem_list_bytes(&a->mem, MEM_FAST) && got[MEM_FAST] > 40);

    mem_free_all(&a->mem);
    mem_free_all(&b->mem);
    proc_table_mem_programs(&t, got);
    assert(got[MEM_PSRAM] == 5000 && got[MEM_FAST] == 0);
    a->image_size = 0;
}

static int images_freed;

static void count_free(void *image)
{
    (void)image;
    images_freed++;
}

// The image is freed with the slot, whichever way the slot goes: waited
// for, a child of the kernel ending, or a zombie orphan reaped.
static void test_image_is_freed_with_the_slot(void)
{
    proc_table_init(&t);
    images_freed = 0;
    int image;
    proc_rec_t *shell = add("shell", 0);
    proc_rec_t *child = add("child", shell->info.pid);
    child->image = &image;
    child->image_free = count_free;
    assert(!proc_table_end(&t, child, PROC_EXITED, 0));
    assert(images_freed == 0);   // a zombie keeps it until waited for
    proc_table_free(child);
    assert(images_freed == 1);

    proc_rec_t *daemon = add("daemon", 0);
    daemon->image = &image;
    daemon->image_free = count_free;
    assert(proc_table_end(&t, daemon, PROC_EXITED, 0));
    assert(images_freed == 2);

    proc_rec_t *zombie = add("zombie", shell->info.pid);
    zombie->image = &image;
    zombie->image_free = count_free;
    assert(!proc_table_end(&t, zombie, PROC_EXITED, 0));
    assert(proc_table_end(&t, shell, PROC_EXITED, 0));   // reaps the zombie
    assert(images_freed == 3);

    proc_rec_t *builtin = add("builtin", 0);   // no image: nothing to free
    assert(proc_table_end(&t, builtin, PROC_EXITED, 0));
    assert(images_freed == 3);
}

static void test_cwd_is_inherited(void)
{
    proc_table_init(&t);
    proc_rec_t *shell = add("shell", 0);
    assert(strcmp(shell->cwd, "/") == 0);   // the kernel's child starts at the root
    strcpy(shell->cwd, "/sd/games");
    proc_rec_t *child = add("lua", shell->info.pid);
    assert(strcmp(child->cwd, "/sd/games") == 0);
    strcpy(shell->cwd, "/sys");   // a copy: the parent moving on does not move it
    assert(strcmp(child->cwd, "/sd/games") == 0);
}

static void test_env_is_inherited(void)
{
    proc_table_init(&t);
    proc_rec_t *parent = add("sh", 0);
    assert(parent->env == NULL);   // the kernel's children start with none
    assert(proc_env_set(&parent->env, "PATH", "/sys", true) == 0);
    proc_rec_t *child = add("hello", parent->info.pid);
    assert(strcmp(proc_env_get(child->env, "PATH"), "/sys") == 0);
    assert(proc_env_set(&child->env, "PATH", "/sd", true) == 0);   // its own copy
    assert(strcmp(proc_env_get(parent->env, "PATH"), "/sys") == 0);
    proc_table_free(child);
}

static proc_rec_t *add_in(const char *name, int parent, int pgid, int expect)
{
    proc_rec_t *rec = NULL;
    char *argv[] = { (char *)name };
    assert(proc_table_add(&t, name, parent, 1, argv, pgid, &rec) == expect);
    return rec;
}

static void test_process_groups(void)
{
    proc_table_init(&t);
    proc_rec_t *k = add("kshell", 0);                     // pid 1
    assert(k->info.pgid == 1);                            // kernel child: own group
    proc_rec_t *sh = add_in("sh", 1, PROC_PGID_NEW, 0);   // pid 2
    assert(sh->info.pgid == 2);
    proc_rec_t *a = add_in("a", 2, PROC_PGID_NEW, 0);     // pid 3, leads a pipeline
    proc_rec_t *b = add_in("b", 2, 3, 0);                 // joins it
    assert(a->info.pgid == 3 && b->info.pgid == 3);
    proc_rec_t *c = add_in("c", 2, PROC_PGID_INHERIT, 0);
    assert(c->info.pgid == 2);                            // the parent's
    add_in("d", 2, 99, -EPERM);                           // no such group
    add_in("d", 2, -2, -EINVAL);
    assert(proc_table_group_exists(&t, 3));
    proc_table_end(&t, a, PROC_EXITED, 0);
    assert(proc_table_group_exists(&t, 3));               // b still runs in it
    proc_table_end(&t, b, PROC_EXITED, 0);
    assert(proc_table_group_exists(&t, 3));               // zombies count
    add_in("e", 2, 3, 0);                                 // so joining still works
    proc_table_free(a);
    proc_table_free(b);
    proc_table_end(&t, proc_table_find(&t, 6), PROC_EXITED, 0);
    proc_table_free(proc_table_find(&t, 6));
    assert(!proc_table_group_exists(&t, 3));
    add_in("f", 2, 3, -EPERM);
}

static void test_ended_child(void)
{
    proc_table_init(&t);
    add("sh", 0);                       // pid 1
    proc_rec_t *a = add("a", 1);        // pid 2
    proc_rec_t *b = add("b", 1);        // pid 3
    add("other", 0);                    // pid 4, not sh's
    bool found;
    assert(proc_table_ended_child(&t, 1, -1, &found) == NULL && found);
    assert(proc_table_ended_child(&t, 1, 4, &found) == NULL && !found);
    assert(proc_table_ended_child(&t, 2, -1, &found) == NULL && !found);   // no children
    proc_table_end(&t, b, PROC_EXITED, 7);
    assert(proc_table_ended_child(&t, 1, -1, &found) == b && found);
    assert(proc_table_ended_child(&t, 1, 2, &found) == NULL && found);    // a still runs
    proc_table_end(&t, a, PROC_KILLED, 130);
    assert(proc_table_ended_child(&t, 1, 2, &found) == a);
}

int main(void)
{
    test_ended_child();
    test_env_is_inherited();
    test_process_groups();
    test_cwd_is_inherited();
    test_pids_grow_from_one();
    test_pids_wrap_and_skip_used();
    test_argv_is_copied_and_ends_with_null();
    test_no_arguments();
    test_bad_arguments();
    test_long_name_is_cut();
    test_full_table();
    test_child_of_a_process_stays_a_zombie();
    test_child_of_the_kernel_is_freed_at_once();
    test_orphans_pass_to_the_kernel();
    test_find_task();
    test_list_counts_threads_and_end_clears_them();
    test_list_is_sorted_by_pid();
    test_list_shows_memory_use();
    test_mem_programs();
    test_image_is_freed_with_the_slot();
    printf("proc_table: all tests passed\n");
    return 0;
}
