// pthread mutexes and condition variables (sdk/symbols.txt), for the
// threads of one process.
//
// A pthread_mutex_t or pthread_cond_t holds a pointer to a block of the
// process's own memory (ace_malloc_fast: internal RAM, freed with the
// process even if never destroyed). The static initializers
// (PTHREAD_MUTEX_INITIALIZER, ..._COND_...) are 0xFFFFFFFF: the block is
// made on first use.
//
// Every wait is in steps (PROC_WAIT_STEP_MS) that check whether the
// process is being stopped, so a thread waiting forever on a mutex can
// still be killed.
#include <errno.h>
#include <pthread.h>
#include <stdint.h>

#include "esp_memory_utils.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "proc_own.h"
#include "proc_thread.h"

#define MUTEX_MAGIC 0x6d757478   // "mutx"
#define COND_MAGIC  0x636f6e64   // "cond"
#define UNSET       0xFFFFFFFFu  // the static initializers
#define STEP        pdMS_TO_TICKS(PROC_WAIT_STEP_MS)

typedef struct {
    uint32_t magic;
    int type;   // PTHREAD_MUTEX_NORMAL, _RECURSIVE or _ERRORCHECK
    StaticSemaphore_t buf;
    SemaphoreHandle_t sem;   // a FreeRTOS mutex, recursive for _RECURSIVE
} mutex_t;

// A thread waiting on a condition variable: on its own stack, in the
// variable's list until signaled or its wait ends.
typedef struct waiter {
    struct waiter *next;
    SemaphoreHandle_t wake;   // the thread's (proc_thread_wake)
    bool signaled;
} waiter_t;

typedef struct {
    uint32_t magic;
    waiter_t *waiters;   // oldest first
} cond_t;

// Guards every condition variable's list and the first use of the static
// initializers.
static portMUX_TYPE sync_mux = portMUX_INITIALIZER_UNLOCKED;

// Whether p can be one of our blocks: checked before reading it, so a
// garbage handle fails with EINVAL instead of a fault in kernel code.
static bool plausible(uintptr_t p)
{
    return p != 0 && p % 4 == 0 && esp_ptr_internal((void *)p);
}

// Mutexes.

static mutex_t *mutex_new(int type)
{
    mutex_t *m = proc_malloc_fast(sizeof *m);
    if (m == NULL)
        return NULL;
    m->magic = MUTEX_MAGIC;
    m->type = type;
    m->sem = type == PTHREAD_MUTEX_RECURSIVE ? xSemaphoreCreateRecursiveMutexStatic(&m->buf)
                                             : xSemaphoreCreateMutexStatic(&m->buf);
    return m;
}

static void mutex_free(mutex_t *m)
{
    vSemaphoreDelete(m->sem);
    m->magic = 0;
    proc_free(m);
}

// The mutex behind *handle, made now for a static initializer. Returns 0
// or an errno value.
static int mutex_of(pthread_mutex_t *handle, mutex_t **out)
{
    if (handle == NULL)
        return EINVAL;
    if (*handle == UNSET) {
        mutex_t *m = mutex_new(PTHREAD_MUTEX_NORMAL);
        if (m == NULL)
            return ENOMEM;
        taskENTER_CRITICAL(&sync_mux);
        bool mine = *handle == UNSET;   // another thread may have been first
        if (mine)
            *handle = (pthread_mutex_t)(uintptr_t)m;
        taskEXIT_CRITICAL(&sync_mux);
        if (!mine)
            mutex_free(m);
    }
    mutex_t *m = (mutex_t *)(uintptr_t)*handle;
    if (!plausible((uintptr_t)m) || m->magic != MUTEX_MAGIC)
        return EINVAL;
    *out = m;
    return 0;
}

static bool held_by_caller(const mutex_t *m)
{
    return xSemaphoreGetMutexHolder(m->sem) == xTaskGetCurrentTaskHandle();
}

// Take m within ticks (portMAX_DELAY: no limit). Returns 0 or ETIMEDOUT.
static int mutex_take(mutex_t *m, TickType_t ticks)
{
    if (m->type == PTHREAD_MUTEX_ERRORCHECK && held_by_caller(m))
        return EDEADLK;
    TickType_t start = xTaskGetTickCount();
    for (;;) {
        TickType_t step = STEP;
        if (ticks != portMAX_DELAY) {
            TickType_t waited = xTaskGetTickCount() - start;
            TickType_t left = waited < ticks ? ticks - waited : 0;
            step = left < STEP ? left : STEP;
        }
        BaseType_t got = m->type == PTHREAD_MUTEX_RECURSIVE
                         ? xSemaphoreTakeRecursive(m->sem, step)
                         : xSemaphoreTake(m->sem, step);
        if (got == pdTRUE)
            return 0;
        if (ticks != portMAX_DELAY && xTaskGetTickCount() - start >= ticks)
            return ETIMEDOUT;
        if (proc_stop_asked())
            proc_io_check();   // ends the calling thread; it holds nothing
    }
}

static int mutex_give(mutex_t *m)
{
    // FreeRTOS asserts (halting the chip) when a mutex is given by a task
    // that does not hold it.
    if (!held_by_caller(m))
        return EPERM;
    if (m->type == PTHREAD_MUTEX_RECURSIVE)
        xSemaphoreGiveRecursive(m->sem);
    else
        xSemaphoreGive(m->sem);
    return 0;
}

int proc_pthread_mutexattr_init(pthread_mutexattr_t *attr)
{
    if (attr == NULL)
        return EINVAL;
    *attr = (pthread_mutexattr_t){ .is_initialized = 1, .type = PTHREAD_MUTEX_NORMAL };
    return 0;
}

int proc_pthread_mutexattr_destroy(pthread_mutexattr_t *attr)
{
    if (attr == NULL || !attr->is_initialized)
        return EINVAL;
    attr->is_initialized = 0;
    return 0;
}

int proc_pthread_mutexattr_settype(pthread_mutexattr_t *attr, int type)
{
    if (attr == NULL || !attr->is_initialized || type < PTHREAD_MUTEX_NORMAL
        || type > PTHREAD_MUTEX_DEFAULT)
        return EINVAL;
    attr->type = type == PTHREAD_MUTEX_DEFAULT ? PTHREAD_MUTEX_NORMAL : type;
    return 0;
}

int proc_pthread_mutexattr_gettype(const pthread_mutexattr_t *attr, int *type)
{
    if (attr == NULL || !attr->is_initialized || type == NULL)
        return EINVAL;
    *type = attr->type;
    return 0;
}

int proc_pthread_mutex_init(pthread_mutex_t *handle, const pthread_mutexattr_t *attr)
{
    if (handle == NULL || (attr != NULL && !attr->is_initialized))
        return EINVAL;
    mutex_t *m = mutex_new(attr != NULL ? attr->type : PTHREAD_MUTEX_NORMAL);
    if (m == NULL)
        return ENOMEM;
    *handle = (pthread_mutex_t)(uintptr_t)m;
    return 0;
}

int proc_pthread_mutex_destroy(pthread_mutex_t *handle)
{
    if (handle != NULL && *handle == UNSET)
        return 0;   // never used
    mutex_t *m;
    int err = mutex_of(handle, &m);
    if (err != 0)
        return err;
    if (xSemaphoreGetMutexHolder(m->sem) != NULL)
        return EBUSY;
    mutex_free(m);
    *handle = 0;
    return 0;
}

int proc_pthread_mutex_lock(pthread_mutex_t *handle)
{
    mutex_t *m;
    int err = mutex_of(handle, &m);
    return err != 0 ? err : mutex_take(m, portMAX_DELAY);
}

int proc_pthread_mutex_trylock(pthread_mutex_t *handle)
{
    mutex_t *m;
    int err = mutex_of(handle, &m);
    if (err != 0)
        return err;
    err = mutex_take(m, 0);
    return err == ETIMEDOUT ? EBUSY : err;
}

int proc_pthread_mutex_timedlock(pthread_mutex_t *handle, const struct timespec *abstime)
{
    mutex_t *m;
    int err = mutex_of(handle, &m);
    unsigned ticks;
    if (err == 0)
        err = -proc_ticks_until(abstime, &ticks);
    return err != 0 ? err : mutex_take(m, ticks);
}

int proc_pthread_mutex_unlock(pthread_mutex_t *handle)
{
    mutex_t *m;
    int err = mutex_of(handle, &m);
    return err != 0 ? err : mutex_give(m);
}

// Condition variables.

static int cond_of(pthread_cond_t *handle, cond_t **out)
{
    if (handle == NULL)
        return EINVAL;
    if (*handle == UNSET) {
        cond_t *c = proc_malloc_fast(sizeof *c);
        if (c == NULL)
            return ENOMEM;
        *c = (cond_t){ .magic = COND_MAGIC };
        taskENTER_CRITICAL(&sync_mux);
        bool mine = *handle == UNSET;
        if (mine)
            *handle = (pthread_cond_t)(uintptr_t)c;
        taskEXIT_CRITICAL(&sync_mux);
        if (!mine)
            proc_free(c);
    }
    cond_t *c = (cond_t *)(uintptr_t)*handle;
    if (!plausible((uintptr_t)c) || c->magic != COND_MAGIC)
        return EINVAL;
    *out = c;
    return 0;
}

// Take w out of c's list, if it is still there. Called inside sync_mux.
static void unlink_waiter(cond_t *c, waiter_t *w)
{
    for (waiter_t **p = &c->waiters; *p != NULL; p = &(*p)->next) {
        if (*p == w) {
            *p = w->next;
            return;
        }
    }
}

// Wake the oldest waiter (all with every), in sync_mux.
static void wake(cond_t *c, bool every)
{
    taskENTER_CRITICAL(&sync_mux);
    while (c->waiters != NULL) {
        waiter_t *w = c->waiters;
        c->waiters = w->next;
        w->signaled = true;
        xSemaphoreGive(w->wake);   // a binary semaphore: does not block
        if (!every)
            break;
    }
    taskEXIT_CRITICAL(&sync_mux);
}

// Unlock m, wait for a signal on c within ticks, lock m again. Returns 0
// or ETIMEDOUT (m locked again either way).
static int cond_wait(cond_t *c, mutex_t *m, TickType_t ticks)
{
    if (!held_by_caller(m))
        return EPERM;
    waiter_t w = { .wake = proc_thread_wake() };
    if (w.wake == NULL)
        return EPERM;   // a kernel task
    xSemaphoreTake(w.wake, 0);   // a give left from an earlier wait
    taskENTER_CRITICAL(&sync_mux);
    waiter_t **last = &c->waiters;
    while (*last != NULL)
        last = &(*last)->next;
    *last = &w;
    taskEXIT_CRITICAL(&sync_mux);
    mutex_give(m);

    TickType_t start = xTaskGetTickCount();
    bool stop = false;
    for (;;) {
        TickType_t step = STEP;
        if (ticks != portMAX_DELAY) {
            TickType_t waited = xTaskGetTickCount() - start;
            TickType_t left = waited < ticks ? ticks - waited : 0;
            step = left < STEP ? left : STEP;
        }
        xSemaphoreTake(w.wake, step);
        taskENTER_CRITICAL(&sync_mux);
        bool signaled = w.signaled;
        if (!signaled)
            unlink_waiter(c, &w);   // put back below if it waits on
        taskEXIT_CRITICAL(&sync_mux);
        if (signaled)
            break;
        // w is out of the list now: it lives on this stack, which goes
        // away if the thread is stopped.
        stop = proc_stop_asked();
        if (stop || (ticks != portMAX_DELAY && xTaskGetTickCount() - start >= ticks))
            break;
        taskENTER_CRITICAL(&sync_mux);
        // Back at the end: a waiter that woke for a check loses its place.
        last = &c->waiters;
        while (*last != NULL)
            last = &(*last)->next;
        w.next = NULL;
        *last = &w;
        taskEXIT_CRITICAL(&sync_mux);
    }
    if (stop)
        proc_io_check();   // ends the calling thread
    mutex_take(m, portMAX_DELAY);
    return w.signaled ? 0 : ETIMEDOUT;
}

int proc_pthread_cond_init(pthread_cond_t *handle, const pthread_condattr_t *attr)
{
    (void)attr;   // the only clock is CLOCK_REALTIME, the default
    if (handle == NULL)
        return EINVAL;
    cond_t *c = proc_malloc_fast(sizeof *c);
    if (c == NULL)
        return ENOMEM;
    *c = (cond_t){ .magic = COND_MAGIC };
    *handle = (pthread_cond_t)(uintptr_t)c;
    return 0;
}

int proc_pthread_cond_destroy(pthread_cond_t *handle)
{
    if (handle != NULL && *handle == UNSET)
        return 0;
    cond_t *c;
    int err = cond_of(handle, &c);
    if (err != 0)
        return err;
    taskENTER_CRITICAL(&sync_mux);
    bool busy = c->waiters != NULL;
    taskEXIT_CRITICAL(&sync_mux);
    if (busy)
        return EBUSY;
    c->magic = 0;
    proc_free(c);
    *handle = 0;
    return 0;
}

int proc_pthread_cond_signal(pthread_cond_t *handle)
{
    cond_t *c;
    int err = cond_of(handle, &c);
    if (err == 0)
        wake(c, false);
    return err;
}

int proc_pthread_cond_broadcast(pthread_cond_t *handle)
{
    cond_t *c;
    int err = cond_of(handle, &c);
    if (err == 0)
        wake(c, true);
    return err;
}

int proc_pthread_cond_wait(pthread_cond_t *handle, pthread_mutex_t *mutex)
{
    cond_t *c;
    mutex_t *m;
    int err = cond_of(handle, &c);
    if (err == 0)
        err = mutex_of(mutex, &m);
    return err != 0 ? err : cond_wait(c, m, portMAX_DELAY);
}

int proc_pthread_cond_timedwait(pthread_cond_t *handle, pthread_mutex_t *mutex,
                                const struct timespec *abstime)
{
    cond_t *c;
    mutex_t *m;
    unsigned ticks;
    int err = cond_of(handle, &c);
    if (err == 0)
        err = mutex_of(mutex, &m);
    if (err == 0)
        err = -proc_ticks_until(abstime, &ticks);
    return err != 0 ? err : cond_wait(c, m, ticks);
}

// Condition variable attributes: accepted, with nothing to set.
int proc_pthread_condattr_init(pthread_condattr_t *attr)
{
    if (attr == NULL)
        return EINVAL;
    attr->is_initialized = 1;
    return 0;
}

int proc_pthread_condattr_destroy(pthread_condattr_t *attr)
{
    if (attr == NULL)
        return EINVAL;
    attr->is_initialized = 0;
    return 0;
}
