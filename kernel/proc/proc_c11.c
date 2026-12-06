// C11 <threads.h> (sdk/include/threads.h) on the pthread calls of
// proc_thread.c and proc_sync.c: mostly turning errno values into thrd_*
// results.
#include <errno.h>
#include <stdint.h>
#include <threads.h>
#include <unistd.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "proc_own.h"
#include "proc_thread.h"

static int result_of(int err)
{
    switch (err) {
    case 0:         return thrd_success;
    case EBUSY:     return thrd_busy;
    case ETIMEDOUT: return thrd_timedout;
    case ENOMEM:
    case EAGAIN:    return thrd_nomem;
    default:        return thrd_error;
    }
}

// A C11 start function returns int; pthreads' return void *.
typedef struct {
    thrd_start_t func;
    void *arg;
} start_t;

static void *start_c11(void *p)
{
    start_t start = *(start_t *)p;
    proc_free(p);
    return (void *)(intptr_t)start.func(start.arg);
}

int proc_thrd_create(thrd_t *thr, thrd_start_t func, void *arg)
{
    if (func == NULL)
        return thrd_error;
    start_t *start = proc_malloc(sizeof *start);
    if (start == NULL)
        return thrd_nomem;
    *start = (start_t){ func, arg };
    int err = proc_pthread_create(thr, NULL, start_c11, start);
    if (err != 0)
        proc_free(start);
    return result_of(err);
}

int proc_thrd_join(thrd_t thr, int *res)
{
    void *result;
    int err = proc_pthread_join(thr, &result);
    if (err == 0 && res != NULL)
        *res = (int)(intptr_t)result;
    return result_of(err);
}

int proc_thrd_detach(thrd_t thr)
{
    return result_of(proc_pthread_detach(thr));
}

void proc_thrd_exit(int res)
{
    proc_pthread_exit((void *)(intptr_t)res);
}

int proc_thrd_sleep(const struct timespec *duration, struct timespec *remaining)
{
    if (duration == NULL || duration->tv_sec < 0 || duration->tv_nsec < 0
        || duration->tv_nsec >= 1000000000)
        return -2;
    uint64_t us = (uint64_t)duration->tv_sec * 1000000 + (uint64_t)duration->tv_nsec / 1000;
    while (us > 0) {
        uint32_t step = us > 1000000000 ? 1000000000 : (uint32_t)us;
        proc_usleep(step);   // stops the process here if it is killed
        us -= step;
    }
    if (remaining != NULL)
        *remaining = (struct timespec){ 0 };
    return 0;
}

void proc_thrd_yield(void)
{
    taskYIELD();
}

int proc_mtx_init(mtx_t *mtx, int type)
{
    pthread_mutexattr_t attr;
    proc_pthread_mutexattr_init(&attr);
    proc_pthread_mutexattr_settype(&attr, type & mtx_recursive ? PTHREAD_MUTEX_RECURSIVE
                                                               : PTHREAD_MUTEX_NORMAL);
    return result_of(proc_pthread_mutex_init(mtx, &attr));
}

void proc_mtx_destroy(mtx_t *mtx)
{
    proc_pthread_mutex_destroy(mtx);
}

int proc_mtx_lock(mtx_t *mtx)
{
    return result_of(proc_pthread_mutex_lock(mtx));
}

int proc_mtx_trylock(mtx_t *mtx)
{
    return result_of(proc_pthread_mutex_trylock(mtx));
}

int proc_mtx_timedlock(mtx_t *mtx, const struct timespec *abstime)
{
    return result_of(proc_pthread_mutex_timedlock(mtx, abstime));
}

int proc_mtx_unlock(mtx_t *mtx)
{
    return result_of(proc_pthread_mutex_unlock(mtx));
}

int proc_cnd_init(cnd_t *cond)
{
    return result_of(proc_pthread_cond_init(cond, NULL));
}

void proc_cnd_destroy(cnd_t *cond)
{
    proc_pthread_cond_destroy(cond);
}

int proc_cnd_signal(cnd_t *cond)
{
    return result_of(proc_pthread_cond_signal(cond));
}

int proc_cnd_broadcast(cnd_t *cond)
{
    return result_of(proc_pthread_cond_broadcast(cond));
}

int proc_cnd_wait(cnd_t *cond, mtx_t *mtx)
{
    return result_of(proc_pthread_cond_wait(cond, mtx));
}

int proc_cnd_timedwait(cnd_t *cond, mtx_t *mtx, const struct timespec *abstime)
{
    return result_of(proc_pthread_cond_timedwait(cond, mtx, abstime));
}

int proc_tss_create(tss_t *key, tss_dtor_t dtor)
{
    return result_of(proc_pthread_key_create(key, dtor));
}

void proc_tss_delete(tss_t key)
{
    proc_pthread_key_delete(key);
}

int proc_tss_set(tss_t key, void *value)
{
    return result_of(proc_pthread_setspecific(key, value));
}
