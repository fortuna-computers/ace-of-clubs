// Processes on FreeRTOS tasks: proc_table.c keeps the records; this file
// adds the tasks, the table lock, waiting and killing.
#include "proc.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/reent.h>

#include "drivers/tty.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "file.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "loader.h"
#include "proc_fd.h"
#include "proc_own.h"
#include "proc_table.h"

static const char *TAG = "proc";

#define STACK_SIZE 8192                    // bytes, unless a program declares more
#define STACK_INTERNAL_MAX (16 * 1024)      // larger stacks go to PSRAM
#define PRIORITY   (tskIDLE_PRIORITY + 1)   // same as the boot task
#define KILL_WAIT  pdMS_TO_TICKS(2000)      // time to stop by itself before force
#define KILL_POLL  pdMS_TO_TICKS(20)
#define WAIT_STEP  pdMS_TO_TICKS(100)      // waitpid checks for a kill this often

// What the table keeps per slot beyond the plain record.
typedef struct {
    proc_main_t entry;
    size_t stack_size;   // bytes
    uintptr_t fault_sp;  // where a CPU fault restarts the task to end it (proc_fault_self)
    StaticSemaphore_t child_ended_buf;
    SemaphoreHandle_t child_ended;   // given when one of its children ends (proc_waitpid)
} proc_os_t;

static proc_table_t table;
static proc_os_t os[PROC_MAX];
static StaticSemaphore_t lock_buf;
static SemaphoreHandle_t lock;   // guards table and os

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

// Ctrl-C on a TTY, called from its input task.
static void interrupt_foreground(int pgid)
{
    int err = proc_kill_group(pgid, PROC_EXIT_INTERRUPTED);
    if (err != 0 && err != -ESRCH)   // -ESRCH: they had just ended
        ESP_LOGE(TAG, "Ctrl-C: interrupting group %d: %s", pgid, strerror(-err));
}

void proc_init(void)
{
    esp_log_set_vprintf(log_to_console);
    proc_table_init(&table);
    lock = xSemaphoreCreateMutexStatic(&lock_buf);
    tty_set_interrupt_handler(interrupt_foreground);
    file_set_wait_check(proc_io_check);
    proc_fault_init();
}

proc_rec_t *proc_fault_self(uintptr_t *sp)
{
    // No lock: an exception handler can't wait. The caller's own record
    // can't change under it, since only its task, now stopped, or a
    // spawn that finished before it ran, writes the fields used here.
    proc_rec_t *rec = current();
    if (rec != NULL)
        *sp = os_of(rec)->fault_sp;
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

// The calling process ends: free what it left, close its streams and fds,
// record it, delete its task.
static void __attribute__((noreturn)) end_self(proc_state_t state, int code)
{
    take();
    proc_rec_t *rec = current();
    if (rec == NULL) {
        give();
        ESP_LOGE(TAG, "proc_exit called by a kernel task, not a process");
        abort();
    }
    rec->exiting = true;
    // The high-water mark shows how close a program came to overflowing,
    // which would halt the chip; that is how stack sizes get tuned.
    size_t stack_size = os_of(rec)->stack_size;
    ESP_LOGI(TAG, "%d %s used %zu of %zu bytes of stack", rec->info.pid, rec->info.name,
             stack_size - uxTaskGetStackHighWaterMark(NULL), stack_size);
    proc_leftovers_t left;
    proc_take_leftovers(rec, &left, false);
    give();

    // Flushes stdout; a killed process's output is dropped (proc_io_check).
    proc_close_leftovers(&left);
    // Back to the boot streams, so ESP-IDF finds nothing to close when it
    // deletes the task.
    stdin = _REENT_STDIN(_GLOBAL_REENT);
    stdout = _REENT_STDOUT(_GLOBAL_REENT);
    stderr = _REENT_STDERR(_GLOBAL_REENT);

    take();
    // As on Unix, where the flush at exit raises SIGPIPE.
    if (rec->pipe_broken && state == PROC_EXITED) {
        state = PROC_KILLED;
        code = PROC_EXIT_PIPE;
    }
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

bool proc_io_check(void)
{
    take();
    proc_rec_t *rec = current();
    bool killed = rec != NULL && rec->kill_asked;
    bool exiting = rec != NULL && rec->exiting;
    give();
    if (!killed)
        return true;
    if (exiting)
        return false;
    end_self(PROC_KILLED, rec->kill_code);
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
    // exit code.
    if (rec != NULL && !exiting)
        end_self(PROC_KILLED, PROC_EXIT_PIPE);
}

static void process_task(void *arg)
{
    proc_rec_t *rec = arg;
    take();   // proc_spawn() holds the lock until the record is complete
    proc_main_t entry = os_of(rec)->entry;
    // Below this frame, so the restart after a fault keeps what lies above
    // it (FreeRTOS's thread-local area at the top of the stack). The 32
    // bytes leave room for the register save area just below a stack
    // pointer.
    char frame_marker;
    os_of(rec)->fault_sp = ((uintptr_t)&frame_marker & ~(uintptr_t)15) - 32;
    int argc = rec->argc;
    char **argv = rec->argv;   // freed only after this process ends
    proc_stdio_use(rec);
    give();

    proc_exit(entry(argc, argv));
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
        *rec->environ_var = rec->env;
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
    // Created "with caps" to choose where the stack goes; such a task must
    // be deleted with vTaskDeleteWithCaps (end_self, force_stop).
    UBaseType_t caps = MALLOC_CAP_8BIT | (stack_size <= STACK_INTERNAL_MAX
                                          ? MALLOC_CAP_INTERNAL : MALLOC_CAP_SPIRAM);
    TaskHandle_t task;
    if (xTaskCreateWithCaps(process_task, rec->info.name, stack_size, rec, PRIORITY,
                            &task, caps) != pdPASS) {
        proc_leftovers_t left;
        proc_take_leftovers(rec, &left, false);
        proc_table_free(rec);
        give();
        proc_close_leftovers(&left);
        ESP_LOGW(TAG, "spawn %s: no memory for its task", name);
        return -ENOMEM;
    }
    rec->task = task;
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

int proc_spawn_file(const char *path, int argc, char *const argv[], tty_t *tty,
                    const int stdio[3], int pgid)
{
    if (path == NULL || (stdio == NULL && tty == NULL))
        return -EINVAL;
    loader_image_t *image;
    proc_main_t entry;
    int err = loader_load(path, &image, &entry);
    if (err != 0) {
        ESP_LOGW(TAG, "spawn %s: %s", path, strerror(-err));
        return err;
    }
    size_t stack_size = loader_stack_size(image);
    if (stack_size > PROC_STACK_MAX) {
        ESP_LOGW(TAG, "spawn %s: declares a %zu-byte stack; the most is %d",
                 path, stack_size, PROC_STACK_MAX);
        loader_free(image);
        return -ENOEXEC;
    }
    if (stack_size < STACK_SIZE)
        stack_size = STACK_SIZE;
    const char *slash = strrchr(path, '/');
    return spawn(slash != NULL ? slash + 1 : path, entry, image, stack_size, argc, argv,
                 tty, stdio, pgid);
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

// Stop rec's task where it stands. Its memory is freed and its standard
// streams cut off before the task is deleted: ESP-IDF closes those when it
// deletes the task, maybe later from the idle task. Its other streams and
// its fds come back in left, to be closed once the lock is given back.
// Called with the lock held.
static void force_stop(proc_rec_t *rec, proc_leftovers_t *left)
{
    ESP_LOGW(TAG, "%d %s did not stop by itself; stopping it by force "
             "(a lock it held stays taken)", rec->info.pid, rec->info.name);
    TaskHandle_t task = rec->task;
    vTaskSuspend(task);
    proc_take_leftovers(rec, left, true);
    vTaskDeleteWithCaps(task);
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

size_t proc_list(proc_info_t *out, size_t max)
{
    take();
    size_t count = proc_table_list(&table, out, max);
    give();
    return count;
}
