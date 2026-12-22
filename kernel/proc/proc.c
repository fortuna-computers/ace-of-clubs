// Processes on FreeRTOS tasks: proc_table.c keeps the records; this file
// adds the threads (one task each), the table lock, waiting and killing.
// The program-facing pthread calls are in proc_thread.c.
#include "proc.h"

#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/reent.h>
#include <sys/stat.h>

#include "drivers/tty.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "file.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "gfx.h"
#include "loader.h"
#include "proc_fd.h"
#include "proc_env.h"
#include "proc_own.h"
#include "proc_shebang.h"
#include "proc_stack.h"
#include "proc_table.h"
#include "proc_thread.h"

static const char *TAG = "proc";

#define STACK_SIZE 8192                    // bytes, unless a program declares more
#define PRIORITY   (tskIDLE_PRIORITY + 1)   // same as the boot task
#define KILL_WAIT  pdMS_TO_TICKS(2000)      // time to stop by itself before force
#define KILL_POLL  pdMS_TO_TICKS(20)
#define WAIT_STEP  pdMS_TO_TICKS(PROC_WAIT_STEP_MS)   // waitpid checks for a kill this often

// One thread of a process: a FreeRTOS task, kernel memory. A joinable
// thread that ended keeps its record (task NULL) until it is joined.
typedef struct {
    proc_rec_t *rec;
    int slot;                  // its index in rec->tasks and os_of(rec)->threads
    unsigned id;               // its pthread_t
    TaskHandle_t task;         // NULL once it ended
    size_t stack_size;         // bytes
    bool stack_psram;          // its stack went to PSRAM (proc_stack_in_psram)
    uintptr_t fault_sp;        // where a CPU fault restarts it to end the process (proc_fault_self)
    proc_thread_entry_t entry; // NULL for main's thread, which runs os_of(rec)->entry
    void *arg;
    bool detached;
    bool joined;               // a thread waits in proc_thread_join for it
    SemaphoreHandle_t joiner_wake;   // that thread's wake, given when this one ends
    void *result;              // what it ended with, for join
    StaticSemaphore_t wake_buf;
    SemaphoreHandle_t wake;    // wakes it from a wait (join, condition variables)
    void *values[PROC_KEYS_MAX];   // its pthread key values
} thread_t;

// What the table keeps per slot beyond the plain record.
typedef struct {
    proc_main_t entry;
    size_t stack_size;   // bytes: main's, and the default for its other threads
    thread_t *threads[PROC_THREADS_MAX];   // slot 0 is main's; NULL when free
    StaticSemaphore_t child_ended_buf;
    SemaphoreHandle_t child_ended;   // given when one of its children ends (proc_waitpid)
} proc_os_t;

static proc_table_t table;
static proc_os_t os[PROC_MAX];
static StaticSemaphore_t lock_buf;
static SemaphoreHandle_t lock;   // guards table, os, the threads and the counts below
static int thread_count;         // thread records in all processes (PROC_THREADS_TOTAL)
static bool ending_all;          // proc_end_all began: no new process starts
static unsigned last_thread_id;

static void take(void)
{
    configASSERT(lock != NULL);   // proc_init() not called
    xSemaphoreTake(lock, portMAX_DELAY);
}

static void give(void)
{
    xSemaphoreGive(lock);
}

static proc_os_t *os_of(const proc_rec_t *rec)
{
    return &os[rec - table.recs];
}

static proc_rec_t *current(void)
{
    return proc_table_find_task(&table, xTaskGetCurrentTaskHandle());
}

// The calling thread's record in rec, the calling process's record.
static thread_t *current_thread(proc_rec_t *rec)
{
    TaskHandle_t self = xTaskGetCurrentTaskHandle();
    for (int k = 0; k < PROC_THREADS_MAX; k++)
        if (rec->tasks[k] == self)
            return os_of(rec)->threads[k];
    return NULL;   // not reached for the calling process's record
}

// A new thread record in rec's free slot k, or NULL (memory). Called with
// the lock held.
static thread_t *thread_new(proc_rec_t *rec, int k, size_t stack_size)
{
    thread_t *th = heap_caps_calloc(1, sizeof *th, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (th == NULL)
        return NULL;
    th->rec = rec;
    th->slot = k;
    th->id = ++last_thread_id;
    if (th->id == 0)   // wrapped: 0 is no thread
        th->id = ++last_thread_id;
    th->stack_size = stack_size;
    th->wake = xSemaphoreCreateBinaryStatic(&th->wake_buf);
    os_of(rec)->threads[k] = th;
    thread_count++;
    return th;
}

// Free rec's thread record in slot k. Its task is gone or never ran.
// Called with the lock held.
static void thread_free(proc_rec_t *rec, int k)
{
    thread_t *th = os_of(rec)->threads[k];
    if (th == NULL)
        return;
    os_of(rec)->threads[k] = NULL;
    rec->tasks[k] = NULL;
    free(th);
    thread_count--;
}

static void threads_free(proc_rec_t *rec)
{
    for (int k = 0; k < PROC_THREADS_MAX; k++)
        thread_free(rec, k);
}

// Threads of rec whose task still runs, the caller's included.
static int live_threads(const proc_rec_t *rec)
{
    int n = 0;
    for (int k = 0; k < PROC_THREADS_MAX; k++)
        n += rec->tasks[k] != NULL;
    return n;
}

// Log how much of th's stack it used. The high-water mark shows how close
// a program came to overflowing, which would halt the chip; that is how
// stack sizes get tuned. Called by th itself.
static void log_stack(const proc_rec_t *rec, const thread_t *th)
{
    size_t used = th->stack_size - uxTaskGetStackHighWaterMark(NULL);
    const char *where = th->stack_psram && th->stack_size <= STACK_INTERNAL_MAX ? " (PSRAM)" : "";
    if (th->slot == 0)
        ESP_LOGI(TAG, "%d %s used %zu of %zu bytes of stack%s", rec->info.pid, rec->info.name,
                 used, th->stack_size, where);
    else
        ESP_LOGI(TAG, "%d %s thread %u used %zu of %zu bytes of stack%s", rec->info.pid,
                 rec->info.name, th->id, used, th->stack_size, where);
}

// The calling thread, of a process another thread is ending, goes away
// quietly: that thread frees what the process owned. Called with the lock
// held, which it gives back.
static void __attribute__((noreturn)) vanish(proc_rec_t *rec, thread_t *th)
{
    rec->tasks[th->slot] = NULL;
    th->task = NULL;
    // It may stop inside a stdio call: the ender could not close that stream.
    proc_release_stream_locks(rec);
    // ... or inside a syscall holding files: its nodes die with its stack (16.9).
    proc_use_drop_t uses = { 0 };
    proc_use_detach(rec, xTaskGetCurrentTaskHandle(), &uses);
    give();
    proc_use_drop_close(&uses);
    vTaskDeleteWithCaps(NULL);
    abort();   // not reached
}

proc_rec_t *proc_lock_self(void)
{
    take();
    return current();
}

void proc_unlock(void)
{
    give();
}

bool proc_group_exists_locked(int pgid)
{
    return proc_table_group_exists(&table, pgid);
}

// proc_self() for callers holding the lock.
static int self_locked(void)
{
    proc_rec_t *rec = current();
    return rec != NULL ? rec->info.pid : 0;
}

// Kernel logs always go to the debug console. ESP_LOG prints to the
// calling task's stdout, which in a process is its TTY.
static int log_to_console(const char *fmt, va_list args)
{
    return vfprintf(_REENT_STDOUT(_GLOBAL_REENT), fmt, args);
}

// Ctrl-C (SIGINT) or a hang-up (SIGHUP) on a TTY, called from the task
// that fed its input or closed its pty's master side. The group ends as if
// killed by the signal: 128 + sig (130 for Ctrl-C, 129 for a hang-up).
static void interrupt_foreground(int pgid, int sig)
{
    int err = proc_kill_group(pgid, 128 + sig);
    if (err != 0 && err != -ESRCH)   // -ESRCH: they had just ended
        ESP_LOGE(TAG, "%s: ending group %d: %s", sig == SIGHUP ? "hang-up" : "Ctrl-C",
                 pgid, strerror(-err));
}

void proc_init(void)
{
    esp_log_set_vprintf(log_to_console);
    proc_table_init(&table);
    lock = xSemaphoreCreateMutexStatic(&lock_buf);
    tty_set_interrupt_handler(interrupt_foreground);
    file_set_wait_check(proc_io_check);
    tty_set_change_hook(file_poll_wake);   // poll() sees terminal input
    gfx_set_change_hook(file_poll_wake);   // and the graphics card's events
    proc_fault_init();
}

proc_rec_t *proc_fault_self(uintptr_t *sp)
{
    // No lock: an exception handler can't wait. The caller's own record
    // can't change under it, since only its task, now stopped, or a
    // spawn or thread start that finished before it ran, writes the fields
    // used here.
    proc_rec_t *rec = current();
    if (rec != NULL)
        *sp = current_thread(rec)->fault_sp;
    return rec;
}


// Record that rec ended and wake its parent. Called with the lock held.
static void finish(proc_rec_t *rec, proc_state_t state, int code)
{
    ESP_LOGI(TAG, "%d %s %s (exit %d)", rec->info.pid, rec->info.name,
             state == PROC_KILLED ? "killed" : "ended", code);
    proc_rec_t *parent = proc_table_find(&table, rec->info.parent);
    if (!proc_table_end(&table, rec, state, code) && parent != NULL)
        xSemaphoreGive(os_of(parent)->child_ended);
}

// Stop rec's threads other than the caller (rec's ender): each goes away
// at its next check (vanish), and those still running after KILL_WAIT are
// deleted where they stand. Called without the lock.
static void stop_other_threads(proc_rec_t *rec)
{
    for (TickType_t waited = 0; waited < KILL_WAIT; waited += KILL_POLL) {
        take();
        int others = live_threads(rec) - 1;
        give();
        if (others == 0)
            return;
        vTaskDelay(KILL_POLL);
    }
    take();
    proc_use_drop_t uses = { 0 };
    TaskHandle_t self = xTaskGetCurrentTaskHandle();
    for (int k = 0; k < PROC_THREADS_MAX; k++) {
        TaskHandle_t task = rec->tasks[k];
        if (task == NULL || task == self)
            continue;
        ESP_LOGW(TAG, "%d %s thread %u did not stop by itself; stopping it by force "
                 "(a lock it held stays taken)", rec->info.pid, rec->info.name,
                 os_of(rec)->threads[k]->id);
        vTaskSuspend(task);
        proc_use_detach(rec, task, &uses);   // before the delete: its nodes are on its stack
        vTaskDeleteWithCaps(task);
        rec->tasks[k] = NULL;
        os_of(rec)->threads[k]->task = NULL;
    }
    give();
    proc_use_drop_close(&uses);
}

// The calling process ends: stop its other threads, free what it left,
// close its streams and fds, record it, delete the calling task. A thread
// of a process another thread is already ending just goes away.
static void __attribute__((noreturn)) end_self(proc_state_t state, int code)
{
    take();
    proc_rec_t *rec = current();
    if (rec == NULL) {
        give();
        ESP_LOGE(TAG, "proc_exit called by a kernel task, not a process");
        abort();
    }
    thread_t *th = current_thread(rec);
    if (rec->exiting)
        vanish(rec, th);   // the ender (which never comes back here) frees it all
    rec->exiting = true;
    rec->exit_task = th->task;
    log_stack(rec, th);
    // Ending from inside a syscall (a kill seen by proc_io_check): let go of
    // what that call held.
    proc_use_drop_t uses = { 0 };
    proc_use_detach(rec, xTaskGetCurrentTaskHandle(), &uses);
    give();
    proc_use_drop_close(&uses);

    // Until they are gone, rec stays: only this task ends it, and a kill
    // leaves an exiting process alone (stop_all).
    stop_other_threads(rec);
    take();
    proc_leftovers_t left;
    proc_take_leftovers(rec, &left, false);
    give();

    // Flushes stdout; a killed process's output is dropped (proc_io_check).
    proc_close_leftovers(&left);

    take();
    // As on Unix, where the flush at exit raises SIGPIPE.
    if (rec->pipe_broken && state == PROC_EXITED) {
        state = PROC_KILLED;
        code = PROC_EXIT_PIPE;
    }
    threads_free(rec);   // the calling task's record too: it is not used again
    finish(rec, state, code);
    give();
    vTaskDeleteWithCaps(NULL);
    abort();   // not reached
}

void proc_exit(int code)
{
    end_self(PROC_EXITED, code);
}

void proc_end_fault(int code)
{
    end_self(PROC_KILLED, code);
}

bool proc_stop_asked(void)
{
    take();
    proc_rec_t *rec = current();
    bool stop = rec != NULL
        && (rec->exiting ? rec->exit_task != xTaskGetCurrentTaskHandle() : rec->kill_asked);
    give();
    return stop;
}

bool proc_io_check(void)
{
    take();
    proc_rec_t *rec = current();
    if (rec == NULL) {
        give();
        return true;
    }
    bool ender = rec->exiting && rec->exit_task == xTaskGetCurrentTaskHandle();
    if (rec->exiting && !ender)
        vanish(rec, current_thread(rec));
    bool killed = rec->kill_asked;
    int kill_code = rec->kill_code;
    give();
    if (!killed)
        return true;
    if (ender)
        return false;
    end_self(PROC_KILLED, kill_code);
}

void proc_pipe_broken(void)
{
    take();
    proc_rec_t *rec = current();
    bool first = rec != NULL && !rec->pipe_broken;
    bool exiting = rec != NULL && rec->exiting;
    if (rec != NULL)
        rec->pipe_broken = true;
    give();
    if (first)
        ESP_LOGI(TAG, "%d %s wrote to a pipe no one reads", rec->info.pid, rec->info.name);
    // While exiting, its leftover output is dropped and end_self sets the
    // exit code (another thread of an exiting process vanishes at its next
    // check).
    if (rec != NULL && !exiting)
        end_self(PROC_KILLED, PROC_EXIT_PIPE);
}

// Does nothing: set as each thread's newlib cleanup, so deleting its task
// leaves its stdin, stdout and stderr (the process's, shared) open. The
// process closes them itself when it ends.
static void keep_streams(struct _reent *r)
{
    (void)r;
}

// Every thread's task, main's included.
static void thread_task(void *arg)
{
    thread_t *th = arg;
    take();   // the creator holds the lock until the record is complete
    proc_rec_t *rec = th->rec;
    // Below this frame, so the restart after a fault keeps what lies above
    // it (FreeRTOS's thread-local area at the top of the stack). The 32
    // bytes leave room for the register save area just below a stack
    // pointer.
    char frame_marker;
    th->fault_sp = ((uintptr_t)&frame_marker & ~(uintptr_t)15) - 32;
    _REENT_CLEANUP(__getreent()) = keep_streams;
    proc_stdio_use(rec);
    proc_thread_entry_t entry = th->entry;
    void *entry_arg = th->arg;
    proc_main_t main_entry = os_of(rec)->entry;
    int argc = rec->argc;
    char **argv = rec->argv;   // freed only after this process ends
    give();

    if (entry == NULL)
        proc_exit(main_entry(argc, argv));
    proc_pthread_exit(entry(entry_arg));
}

// Create the task for th, rec's new thread, with the lock held. Created
// "with caps" to choose where the stack goes (proc_stack_in_psram); such a
// task must be deleted with vTaskDeleteWithCaps (end_self, vanish, force_stop).
static bool thread_start(proc_rec_t *rec, thread_t *th)
{
    size_t internal_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    size_t internal_largest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    th->stack_psram = proc_stack_in_psram(th->stack_size, internal_free, internal_largest);
    if (th->stack_psram && th->stack_size <= STACK_INTERNAL_MAX)
        ESP_LOGW(TAG, "%s: %zu-byte stack in PSRAM (internal RAM free %zu, largest %zu)",
                 rec->info.name, th->stack_size, internal_free, internal_largest);
    UBaseType_t caps = MALLOC_CAP_8BIT | (th->stack_psram ? MALLOC_CAP_SPIRAM : MALLOC_CAP_INTERNAL);
    TaskHandle_t task;
    if (xTaskCreateWithCaps(thread_task, rec->info.name, th->stack_size, th, PRIORITY,
                            &task, caps) != pdPASS) {
        if (th->stack_psram)
            return false;
        // Another task took internal RAM since the check above.
        ESP_LOGW(TAG, "%s: no internal RAM for a %zu-byte stack; trying PSRAM",
                 rec->info.name, th->stack_size);
        th->stack_psram = true;
        if (xTaskCreateWithCaps(thread_task, rec->info.name, th->stack_size, th, PRIORITY,
                                &task, MALLOC_CAP_8BIT | MALLOC_CAP_SPIRAM) != pdPASS)
            return false;
    }
    th->task = task;
    rec->tasks[th->slot] = task;
    return true;
}

static void free_image(void *image)
{
    loader_free(image);
}

// The new process's fds 0, 1 and 2, one holder each (see proc_spawn):
// the caller's fds stdio[0..2], or tty for all three. Returns 0, -EBADF or
// -ENOMEM. Called with the lock held.
static int stdio_files(const int stdio[3], tty_t *tty, file_t *files[3])
{
    if (stdio == NULL) {
        file_t *t = file_open_tty(tty);
        if (t == NULL)
            return -ENOMEM;
        files[0] = t;
        files[1] = file_ref(t);
        files[2] = file_ref(t);
        return 0;
    }
    proc_rec_t *caller = current();
    for (int i = 0; i < 3; i++) {
        files[i] = caller != NULL ? proc_fd_get(caller->fds, stdio[i]) : NULL;
        if (files[i] == NULL)
            return -EBADF;
    }
    for (int i = 0; i < 3; i++)
        file_ref(files[i]);
    return 0;
}

// Start entry in a new process. A non-NULL image is the loaded program
// entry lives in: the process owns it from here on, even when the spawn
// fails, and it is freed along with the process's slot.
static int spawn(const char *name, proc_main_t entry, loader_image_t *image,
                 size_t stack_size, int argc, char *const argv[], tty_t *tty,
                 const int stdio[3], int pgid)
{
    if (entry == NULL || (stdio == NULL && tty == NULL)) {
        loader_free(image);
        return -EINVAL;
    }
    take();
    if (ending_all) {   // the system is shutting down
        give();
        loader_free(image);
        ESP_LOGW(TAG, "spawn %s: refused, shutting down", name != NULL ? name : "(null)");
        return -EAGAIN;
    }
    file_t *files[3];
    int err = stdio_files(stdio, tty, files);
    proc_rec_t *rec;
    if (err == 0) {
        err = proc_table_add(&table, name, self_locked(), argc, argv, pgid, &rec);
        if (err != 0)
            for (int i = 0; i < 3; i++)
                file_close(files[i]);   // quick: a terminal, or the caller still holds it
    }
    if (err != 0) {
        give();
        loader_free(image);
        ESP_LOGW(TAG, "spawn %s: %s", name != NULL ? name : "(null)", strerror(-err));
        return err;
    }
    rec->image = image;
    rec->image_free = free_image;
    rec->image_size = image != NULL ? loader_image_size(image) : 0;
    rec->environ_var = image != NULL ? loader_environ(image) : NULL;
    if (rec->environ_var != NULL)
        *rec->environ_var = proc_env_for_program(rec->env);
    proc_os_t *o = os_of(rec);
    o->entry = entry;
    o->stack_size = stack_size;
    o->child_ended = xSemaphoreCreateBinaryStatic(&o->child_ended_buf);
    if (!proc_stdio_open(rec, files)) {
        proc_table_free(rec);
        give();
        ESP_LOGW(TAG, "spawn %s: no memory for its streams", name);
        return -ENOMEM;
    }
    thread_t *th = thread_count < PROC_THREADS_TOTAL ? thread_new(rec, 0, stack_size) : NULL;
    if (th == NULL || !thread_start(rec, th)) {
        err = th == NULL && thread_count >= PROC_THREADS_TOTAL ? -EAGAIN : -ENOMEM;
        threads_free(rec);
        proc_leftovers_t left;
        proc_take_leftovers(rec, &left, false);
        proc_table_free(rec);
        give();
        proc_close_leftovers(&left);
        ESP_LOGW(TAG, "spawn %s: %s for its task (stack %zu bytes, internal RAM free %zu, "
                 "largest block %zu)", name,
                 err == -EAGAIN ? "too many threads" : "no memory", stack_size,
                 heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                 heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
        return err;
    }
    int pid = rec->info.pid;
    ESP_LOGI(TAG, "%d %s started by %d, group %d", pid, rec->info.name, rec->info.parent,
             rec->info.pgid);
    give();
    return pid;
}

int proc_spawn(const char *name, proc_main_t entry, int argc, char *const argv[],
               tty_t *tty, const int stdio[3], int pgid)
{
    return spawn(name, entry, NULL, STACK_SIZE, argc, argv, tty, stdio, pgid);
}

// Only executable files run (FAT's System attribute, or a program on /sys).
static int check_executable(const char *path)
{
    struct stat st;
    int err = proc_stat_full(path, &st);
    if (err != 0) {
        ESP_LOGW(TAG, "spawn %s: %s", path, strerror(-err));
        return err;
    }
    if (!S_ISREG(st.st_mode) || !(st.st_mode & 0111)) {
        ESP_LOGW(TAG, "spawn %s: not executable (chmod +x)", path);
        return -EACCES;
    }
    return 0;
}

// Read the file's first bytes (for a `#!` line). Returns the count or -errno.
static int read_head(const char *path, char *buf, size_t size)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL)
        return errno != 0 ? -errno : -EIO;
    size_t n = fread(buf, 1, size, file);
    fclose(file);
    return (int)n;
}

int proc_spawn_file(const char *path, int argc, char *const argv[], tty_t *tty,
                    const int stdio[3], int pgid)
{
    if (path == NULL || (stdio == NULL && tty == NULL))
        return -EINVAL;
    int err = check_executable(path);
    if (err != 0)
        return err;

    // A `#!` script runs its interpreter, with the script's path as an argument.
    // The interpreter's argv is copied by spawn(), so local buffers are enough.
    char head[PROC_SHEBANG_HEAD], interp[PROC_SHEBANG_MAX], arg[PROC_SHEBANG_MAX];
    int got = read_head(path, head, sizeof head);
    int shebang = got >= 0 ? proc_shebang_parse(head, (size_t)got, interp, arg) : 0;
    if (shebang < 0) {
        ESP_LOGW(TAG, "spawn %s: bad #! line", path);
        return shebang;
    }
    const char *load_path = path;
    char *const *run_argv = argv;
    int run_argc = argc;
    char **script_argv = NULL;
    if (shebang == 1) {
        ESP_LOGD(TAG, "spawn %s: #! %s", path, interp);
        err = check_executable(interp);
        if (err != 0)
            return err;
        got = read_head(interp, head, 2);
        if (got == 2 && head[0] == '#' && head[1] == '!') {
            ESP_LOGW(TAG, "spawn %s: interpreter %s is a script itself", path, interp);
            return -ENOEXEC;
        }
        int extra = arg[0] != '\0' ? 2 : 1;   // interp, [arg], then path and argv[1..]
        script_argv = malloc(sizeof(char *) * (size_t)(argc + extra + 1));
        if (script_argv == NULL)
            return -ENOMEM;
        int n = 0;
        script_argv[n++] = interp;
        if (arg[0] != '\0')
            script_argv[n++] = arg;
        script_argv[n++] = (char *)path;
        for (int i = 1; i < argc; i++)
            script_argv[n++] = argv[i];
        script_argv[n] = NULL;
        run_argv = script_argv;
        run_argc = n;
        load_path = interp;
    }

    loader_image_t *image;
    proc_main_t entry;
    err = loader_load(load_path, &image, &entry);
    if (err != 0) {
        ESP_LOGW(TAG, "spawn %s: %s", load_path, strerror(-err));
        free(script_argv);
        return err;
    }
    size_t stack_size = loader_stack_size(image);
    if (stack_size > PROC_STACK_MAX) {
        ESP_LOGW(TAG, "spawn %s: declares a %zu-byte stack; the most is %d",
                 load_path, stack_size, PROC_STACK_MAX);
        loader_free(image);
        free(script_argv);
        return -ENOEXEC;
    }
    if (stack_size < STACK_SIZE)
        stack_size = STACK_SIZE;
    // The process is named after the script, not its interpreter.
    const char *slash = strrchr(path, '/');
    err = spawn(slash != NULL ? slash + 1 : path, entry, image, stack_size, run_argc,
                run_argv, tty, stdio, pgid);
    free(script_argv);
    return err;
}

int proc_self(void)
{
    take();
    int pid = self_locked();
    give();
    return pid;
}

int proc_waitpid(int pid, int *exit_code, bool nohang)
{
    if (pid == 0 || pid < -1)
        return -EINVAL;   // waiting by group: not supported
    take();
    for (;;) {
        // The kernel's children are freed when they end, so it cannot wait.
        proc_rec_t *self = current();
        bool found = false;
        proc_rec_t *child = self != NULL
            ? proc_table_ended_child(&table, self->info.pid, pid, &found) : NULL;
        if (!found) {
            give();
            return -ECHILD;
        }
        if (child != NULL) {
            int child_pid = child->info.pid;
            if (exit_code != NULL)
                *exit_code = child->info.exit_code;
            proc_table_free(child);
            give();
            return child_pid;
        }
        if (nohang) {
            give();
            return 0;
        }
        // finish() gives it when a child ends; a give from an earlier end
        // only costs one more look.
        SemaphoreHandle_t child_ended = os_of(self)->child_ended;
        give();
        xSemaphoreTake(child_ended, WAIT_STEP);
        proc_io_check();   // ends the caller here if it was killed
        take();
    }
}

int proc_wait(int pid, int *exit_code)
{
    if (pid <= 0)
        return -ECHILD;
    int got = proc_waitpid(pid, exit_code, false);
    return got > 0 ? 0 : got;
}

// Stop rec's threads where they stand. Its memory is freed and its
// standard streams cut off before the tasks are deleted. Its streams and
// fds come back in left, to be closed once the lock is given back. Called
// with the lock held.
static void force_stop(proc_rec_t *rec, proc_leftovers_t *left)
{
    ESP_LOGW(TAG, "%d %s did not stop by itself; stopping it by force "
             "(a lock it held stays taken)", rec->info.pid, rec->info.name);
    for (int k = 0; k < PROC_THREADS_MAX; k++)
        if (rec->tasks[k] != NULL)
            vTaskSuspend(rec->tasks[k]);
    proc_take_leftovers(rec, left, true);
    proc_use_detach(rec, NULL, &left->uses);   // before the deletes: the nodes are on the stacks
    for (int k = 0; k < PROC_THREADS_MAX; k++)
        if (rec->tasks[k] != NULL)
            vTaskDeleteWithCaps(rec->tasks[k]);
    threads_free(rec);
    finish(rec, PROC_KILLED, rec->kill_code);
}

// Ask rec to stop with exit_code; the first request's code stays. Called
// with the lock held.
static void ask_stop(proc_rec_t *rec, int exit_code)
{
    ESP_LOGI(TAG, "kill %d %s (exit %d)", rec->info.pid, rec->info.name, exit_code);
    if (!rec->kill_asked) {
        rec->kill_asked = true;
        rec->kill_code = exit_code;
    }
}

static bool running_locked(int pid)
{
    proc_rec_t *rec = proc_table_find(&table, pid);
    return rec != NULL && rec->info.state == PROC_RUNNING;
}

// Wait for the processes in pids, asked to stop, to stop by themselves,
// then stop the rest by force. Called without the lock.
static void stop_all(const int *pids, size_t count)
{
    // Each stops at its next terminal or pipe read or write (proc_io_check).
    // pids are looked up again each time: a slot may be freed and reused
    // meanwhile.
    for (TickType_t waited = 0; waited < KILL_WAIT; waited += KILL_POLL) {
        vTaskDelay(KILL_POLL);
        bool any = false;
        take();
        for (size_t i = 0; i < count && !any; i++)
            any = running_locked(pids[i]);
        give();
        if (!any)
            return;
    }
    for (size_t i = 0; i < count; i++) {
        proc_leftovers_t left = { 0 };
        take();
        proc_rec_t *rec = proc_table_find(&table, pids[i]);
        if (rec != NULL && rec->info.state == PROC_RUNNING && !rec->exiting)
            force_stop(rec, &left);
        give();
        proc_close_leftovers(&left);
    }
}

int proc_kill(int pid, int exit_code)
{
    take();
    proc_rec_t *rec = proc_table_find(&table, pid);
    if (pid <= 0 || pid == self_locked()) {
        give();
        return -EINVAL;
    }
    if (rec == NULL || rec->info.state != PROC_RUNNING) {
        give();
        return -ESRCH;
    }
    ask_stop(rec, exit_code);
    give();
    stop_all(&pid, 1);
    return 0;
}

int proc_kill_group(int pgid, int exit_code)
{
    int pids[PROC_MAX];
    size_t count = 0;
    take();
    int self = self_locked();
    for (size_t i = 0; i < PROC_MAX; i++) {
        proc_rec_t *rec = &table.recs[i];
        if (rec->used && rec->info.state == PROC_RUNNING && rec->info.pgid == pgid
            && rec->info.pid != self) {
            ask_stop(rec, exit_code);
            pids[count++] = rec->info.pid;
        }
    }
    give();
    if (count == 0)
        return -ESRCH;
    // All were asked first, so they stop together, not one after another.
    stop_all(pids, count);
    return 0;
}

void proc_end_all(int except, int exit_code)
{
    int pids[PROC_MAX];
    size_t count = 0;
    take();
    ending_all = true;
    for (size_t i = 0; i < PROC_MAX; i++) {
        proc_rec_t *rec = &table.recs[i];
        if (rec->used && rec->info.state == PROC_RUNNING && rec->info.pid != except) {
            ask_stop(rec, exit_code);
            pids[count++] = rec->info.pid;
        }
    }
    give();
    if (count > 0)
        stop_all(pids, count);   // asked together, so they stop together
}

void proc_mem_totals(size_t programs[MEM_KINDS], size_t stacks[MEM_KINDS])
{
    for (int k = 0; k < MEM_KINDS; k++)
        stacks[k] = 0;
    take();
    proc_table_mem_programs(&table, programs);
    for (size_t i = 0; i < PROC_MAX; i++) {
        if (!table.recs[i].used)
            continue;
        for (size_t k = 0; k < PROC_THREADS_MAX; k++) {
            const thread_t *th = os[i].threads[k];
            if (th != NULL && th->task != NULL)   // its stack is allocated
                stacks[th->stack_psram ? MEM_PSRAM : MEM_FAST] += th->stack_size;
        }
    }
    give();
}

size_t proc_list(proc_info_t *out, size_t max)
{
    take();
    size_t count = proc_table_list(&table, out, max);
    give();
    return count;
}

// Threads (proc_thread.h).

// The calling process's thread id, or NULL. Called with the lock held.
static thread_t *find_thread(proc_rec_t *rec, unsigned id)
{
    for (int k = 0; rec != NULL && k < PROC_THREADS_MAX; k++) {
        thread_t *th = os_of(rec)->threads[k];
        if (th != NULL && th->id == id)
            return th;
    }
    return NULL;
}

int proc_thread_create(proc_thread_entry_t entry, void *arg, size_t stack_size,
                       bool detached, unsigned *id)
{
    if (entry == NULL || stack_size > PROC_STACK_MAX)
        return -EINVAL;
    take();
    proc_rec_t *rec = current();
    if (rec == NULL) {
        give();
        return -ESRCH;
    }
    if (stack_size == 0)
        stack_size = os_of(rec)->stack_size;
    if (stack_size < STACK_SIZE)
        stack_size = STACK_SIZE;
    int k = 0;
    while (k < PROC_THREADS_MAX && os_of(rec)->threads[k] != NULL)
        k++;
    // A process being ended starts nothing new.
    int err = 0;
    thread_t *th = NULL;
    if (k == PROC_THREADS_MAX || thread_count >= PROC_THREADS_TOTAL || rec->exiting)
        err = -EAGAIN;
    else if ((th = thread_new(rec, k, stack_size)) == NULL)
        err = -ENOMEM;
    if (th != NULL) {
        th->entry = entry;
        th->arg = arg;
        th->detached = detached;
        if (!thread_start(rec, th)) {
            thread_free(rec, k);
            err = -ENOMEM;
        }
    }
    if (err == 0) {
        *id = th->id;
        ESP_LOGI(TAG, "%d %s started thread %u (%zu-byte stack)", rec->info.pid,
                 rec->info.name, th->id, stack_size);
    } else {
        ESP_LOGW(TAG, "%d %s: starting a thread: %s", rec->info.pid, rec->info.name,
                 err == -EAGAIN ? "too many threads" : "no memory");
    }
    give();
    return err;
}

void proc_thread_end(void *result)
{
    take();
    proc_rec_t *rec = current();
    if (rec == NULL) {
        give();
        ESP_LOGE(TAG, "pthread_exit called by a kernel task, not a process");
        abort();
    }
    thread_t *th = current_thread(rec);
    if (rec->exiting)
        vanish(rec, th);
    if (live_threads(rec) == 1) {   // the last one ends the process
        give();
        end_self(PROC_EXITED, 0);
    }
    log_stack(rec, th);
    rec->tasks[th->slot] = NULL;
    th->task = NULL;
    th->result = result;
    if (th->detached)
        thread_free(rec, th->slot);
    else if (th->joined)
        xSemaphoreGive(th->joiner_wake);
    give();
    vTaskDeleteWithCaps(NULL);
    abort();   // not reached
}

int proc_thread_join(unsigned id, void **result)
{
    take();
    proc_rec_t *rec = current();
    thread_t *th = find_thread(rec, id);
    thread_t *self = rec != NULL ? current_thread(rec) : NULL;
    int err = 0;
    if (th == NULL)
        err = -ESRCH;
    else if (th == self)
        err = -EDEADLK;
    else if (th->detached || th->joined)
        err = -EINVAL;
    if (err != 0) {
        give();
        return err;
    }
    th->joined = true;
    th->joiner_wake = self->wake;
    xSemaphoreTake(self->wake, 0);   // a give left from an earlier wait
    while (th->task != NULL) {
        give();
        xSemaphoreTake(self->wake, pdMS_TO_TICKS(PROC_WAIT_STEP_MS));
        // Ends the caller if its process is being stopped. th's record
        // stays until the process is freed, so nothing to undo.
        proc_io_check();
        take();
    }
    if (result != NULL)
        *result = th->result;
    thread_free(rec, th->slot);
    give();
    return 0;
}

int proc_thread_detach(unsigned id)
{
    take();
    proc_rec_t *rec = current();
    thread_t *th = find_thread(rec, id);
    int err = th == NULL ? -ESRCH : th->detached || th->joined ? -EINVAL : 0;
    if (err == 0) {
        th->detached = true;
        if (th->task == NULL)   // it already ended
            thread_free(rec, th->slot);
    }
    give();
    return err;
}

unsigned proc_thread_self(void)
{
    take();
    proc_rec_t *rec = current();
    unsigned id = rec != NULL ? current_thread(rec)->id : 0;
    give();
    return id;
}

void **proc_thread_values(void)
{
    take();
    proc_rec_t *rec = current();
    void **values = rec != NULL ? current_thread(rec)->values : NULL;
    give();
    return values;
}

void proc_thread_clear_key_locked(proc_rec_t *rec, int key)
{
    for (int k = 0; k < PROC_THREADS_MAX; k++)
        if (os_of(rec)->threads[k] != NULL)
            os_of(rec)->threads[k]->values[key] = NULL;
}

void *proc_thread_wake(void)
{
    take();
    proc_rec_t *rec = current();
    SemaphoreHandle_t wake = rec != NULL ? current_thread(rec)->wake : NULL;
    give();
    return wake;
}

int proc_ticks_until(const struct timespec *abstime, unsigned *ticks)
{
    if (abstime == NULL || abstime->tv_nsec < 0 || abstime->tv_nsec >= 1000000000)
        return -EINVAL;
    struct timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    int64_t ms = ((int64_t)abstime->tv_sec - now.tv_sec) * 1000
               + (abstime->tv_nsec - now.tv_nsec) / 1000000;
    if (ms <= 0)
        *ticks = 0;
    else
        *ticks = ms > INT32_MAX ? portMAX_DELAY - 1 : pdMS_TO_TICKS((uint32_t)ms) + 1;
    return 0;
}

uint64_t proc_cpu_time_us(void)
{
    uint64_t us = 0;
    take();
    proc_rec_t *rec = current();
    for (int k = 0; rec != NULL && k < PROC_THREADS_MAX; k++) {
        if (rec->tasks[k] == NULL)
            continue;
        TaskStatus_t status;
        vTaskGetInfo(rec->tasks[k], &status, pdFALSE, eRunning);
        us += status.ulRunTimeCounter;
    }
    give();
    return us;
}
