// The pthread calls programs see (sdk/symbols.txt): threads, their
// attributes, keys and pthread_once, on the mechanism in proc.c
// (proc_thread.h). Mutexes and condition variables are in proc_sync.c.
//
// pthread calls return 0 or an errno value; they don't set errno. A
// pthread_t is the thread's id (proc_thread_self).
#include <errno.h>
#include <pthread.h>
#include <sched.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "proc_own.h"
#include "proc_thread.h"

// Rounds of key destructors at a thread's end: a destructor may set a key
// again (POSIX's PTHREAD_DESTRUCTOR_ITERATIONS).
#define DESTRUCTOR_ROUNDS 4

// Guards every pthread_once_t (program memory, so no atomics: compare-and-
// set does not work on PSRAM).
static portMUX_TYPE once_mux = portMUX_INITIALIZER_UNLOCKED;

int proc_pthread_create(pthread_t *thread, const pthread_attr_t *attr,
                        void *(*start)(void *), void *arg)
{
    if (thread == NULL || start == NULL || (attr != NULL && !attr->is_initialized))
        return EINVAL;
    size_t stack_size = attr != NULL ? (size_t)attr->stacksize : 0;
    bool detached = attr != NULL && attr->detachstate == PTHREAD_CREATE_DETACHED;
    unsigned id;
    int err = proc_thread_create(start, arg, stack_size, detached, &id);
    if (err != 0)
        return -err;
    *thread = id;
    return 0;
}

// Run the calling thread's key destructors, as POSIX says: for each key
// with a value and a destructor, the value is cleared and the destructor
// called with it, for up to DESTRUCTOR_ROUNDS rounds while any is set.
static void run_destructors(void)
{
    void **values = proc_thread_values();
    if (values == NULL)
        return;
    for (int round = 0; round < DESTRUCTOR_ROUNDS; round++) {
        bool any = false;
        for (int key = 0; key < PROC_KEYS_MAX; key++) {
            proc_rec_t *rec = proc_lock_self();
            void (*destructor)(void *) = rec->key_used[key] ? rec->key_destructor[key] : NULL;
            proc_unlock();
            void *value = values[key];
            if (destructor == NULL || value == NULL)
                continue;
            values[key] = NULL;
            destructor(value);
            any = true;
        }
        if (!any)
            return;
    }
}

void proc_pthread_exit(void *result)
{
    run_destructors();
    proc_thread_end(result);
}

int proc_pthread_join(pthread_t thread, void **result)
{
    return -proc_thread_join(thread, result);
}

int proc_pthread_detach(pthread_t thread)
{
    return -proc_thread_detach(thread);
}

pthread_t proc_pthread_self(void)
{
    return proc_thread_self();
}

int proc_pthread_equal(pthread_t a, pthread_t b)
{
    return a == b;
}

int proc_sched_yield(void)
{
    taskYIELD();
    return 0;
}

// Attributes. stacksize 0 means main's size; under 8 KB rounds up to 8 KB
// (proc_thread_create).

int proc_pthread_attr_init(pthread_attr_t *attr)
{
    if (attr == NULL)
        return EINVAL;
    *attr = (pthread_attr_t){ .is_initialized = 1, .detachstate = PTHREAD_CREATE_JOINABLE };
    return 0;
}

int proc_pthread_attr_destroy(pthread_attr_t *attr)
{
    if (attr == NULL || !attr->is_initialized)
        return EINVAL;
    attr->is_initialized = 0;
    return 0;
}

int proc_pthread_attr_setstacksize(pthread_attr_t *attr, size_t size)
{
    if (attr == NULL || !attr->is_initialized || size == 0
        || size > PROC_STACK_MAX)
        return EINVAL;
    attr->stacksize = (int)size;
    return 0;
}

int proc_pthread_attr_getstacksize(const pthread_attr_t *attr, size_t *size)
{
    if (attr == NULL || !attr->is_initialized || size == NULL)
        return EINVAL;
    *size = (size_t)attr->stacksize;   // 0: not set, main's size
    return 0;
}

int proc_pthread_attr_setdetachstate(pthread_attr_t *attr, int state)
{
    if (attr == NULL || !attr->is_initialized
        || (state != PTHREAD_CREATE_JOINABLE && state != PTHREAD_CREATE_DETACHED))
        return EINVAL;
    attr->detachstate = state;
    return 0;
}

int proc_pthread_attr_getdetachstate(const pthread_attr_t *attr, int *state)
{
    if (attr == NULL || !attr->is_initialized || state == NULL)
        return EINVAL;
    *state = attr->detachstate;
    return 0;
}

// pthread_once: init_executed is 0 (not run), 1 (running) or 2 (done).

int proc_pthread_once(pthread_once_t *once, void (*init)(void))
{
    if (once == NULL || init == NULL || !once->is_initialized)
        return EINVAL;
    for (;;) {
        taskENTER_CRITICAL(&once_mux);
        int state = once->init_executed;
        if (state == 0)
            once->init_executed = 1;
        taskEXIT_CRITICAL(&once_mux);
        if (state == 2)
            return 0;
        if (state == 0) {
            init();
            taskENTER_CRITICAL(&once_mux);
            once->init_executed = 2;
            taskEXIT_CRITICAL(&once_mux);
            return 0;
        }
        // Another thread runs init: wait for it. Rare and short, so a poll.
        vTaskDelay(1);
        proc_io_check();
    }
}

// Keys: the process's table of keys in its record, each thread's values in
// its thread record. A key is its index.

int proc_pthread_key_create(pthread_key_t *key, void (*destructor)(void *))
{
    if (key == NULL)
        return EINVAL;
    proc_rec_t *rec = proc_lock_self();
    int k = 0;
    while (rec != NULL && k < PROC_KEYS_MAX && rec->key_used[k])
        k++;
    if (rec == NULL || k == PROC_KEYS_MAX) {
        proc_unlock();
        return EAGAIN;
    }
    rec->key_used[k] = true;
    rec->key_destructor[k] = destructor;
    proc_thread_clear_key_locked(rec, k);
    proc_unlock();
    *key = (pthread_key_t)k;
    return 0;
}

int proc_pthread_key_delete(pthread_key_t key)
{
    proc_rec_t *rec = proc_lock_self();
    bool ok = rec != NULL && key < PROC_KEYS_MAX && rec->key_used[key];
    if (ok)
        rec->key_used[key] = false;
    proc_unlock();
    return ok ? 0 : EINVAL;
}

void *proc_pthread_getspecific(pthread_key_t key)
{
    void **values = proc_thread_values();
    return values != NULL && key < PROC_KEYS_MAX ? values[key] : NULL;
}

int proc_pthread_setspecific(pthread_key_t key, const void *value)
{
    proc_rec_t *rec = proc_lock_self();
    bool ok = rec != NULL && key < PROC_KEYS_MAX && rec->key_used[key];
    proc_unlock();
    void **values = proc_thread_values();
    if (!ok || values == NULL)
        return EINVAL;
    values[key] = (void *)value;
    return 0;
}

// Not supported: cancellation, signals to threads, scheduling attributes,
// caller-provided stacks. They fail rather than being missing, so ported
// code that calls them still loads.

int proc_pthread_notsup(void)
{
    return ENOTSUP;
}
