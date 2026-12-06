// C11 threads for programs, on the kernel's pthreads (the toolchain's
// <threads.h> needs a <machine/_threads.h> newlib lacks). Each type is the
// pthread one, so a program may mix the two APIs on the same object.
//
// Limits are the pthread ones: 8 threads per process (main's included), 64
// in the whole system; a new thread's stack is the size the program
// declares for main (STACK_SIZE, at least 8 KB). exit() or returning from
// main ends every thread; thrd_exit() in main's thread keeps the process
// until its last thread ends. No thread_local: the loader has no
// thread-local storage, so a program using it fails to load; use tss_*.
#pragma once
#include <pthread.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef pthread_t thrd_t;
typedef int (*thrd_start_t)(void *);
typedef pthread_mutex_t mtx_t;
typedef pthread_cond_t cnd_t;
typedef pthread_key_t tss_t;
typedef void (*tss_dtor_t)(void *);
typedef pthread_once_t once_flag;

#define ONCE_FLAG_INIT      PTHREAD_ONCE_INIT
#define TSS_DTOR_ITERATIONS 4

enum {
    mtx_plain = 0x1,
    mtx_recursive = 0x2,
    mtx_timed = 0x4,
};

enum {
    thrd_success = 0,
    thrd_busy = 1,       // mtx_trylock: locked by another thread
    thrd_error = 2,
    thrd_nomem = 3,      // thrd_create: out of memory, or a thread limit reached
    thrd_timedout = 4,   // a timed wait ran out
};

void call_once(once_flag *flag, void (*func)(void));

int cnd_broadcast(cnd_t *cond);
void cnd_destroy(cnd_t *cond);
int cnd_init(cnd_t *cond);
int cnd_signal(cnd_t *cond);
// abstime is a CLOCK_REALTIME time (clock_gettime plus the wait).
int cnd_timedwait(cnd_t *restrict cond, mtx_t *restrict mtx,
                  const struct timespec *restrict abstime);
int cnd_wait(cnd_t *cond, mtx_t *mtx);

void mtx_destroy(mtx_t *mtx);
int mtx_init(mtx_t *mtx, int type);
int mtx_lock(mtx_t *mtx);
int mtx_timedlock(mtx_t *restrict mtx, const struct timespec *restrict abstime);
int mtx_trylock(mtx_t *mtx);
int mtx_unlock(mtx_t *mtx);

int thrd_create(thrd_t *thr, thrd_start_t func, void *arg);
thrd_t thrd_current(void);
int thrd_detach(thrd_t thr);
int thrd_equal(thrd_t a, thrd_t b);
_Noreturn void thrd_exit(int res);
int thrd_join(thrd_t thr, int *res);
// Ctrl-C or kill still stop a sleeping thread's process at once. Returns 0,
// or -2 for a bad duration; remaining, if not NULL, is set to zero.
int thrd_sleep(const struct timespec *duration, struct timespec *remaining);
void thrd_yield(void);

int tss_create(tss_t *key, tss_dtor_t dtor);
void tss_delete(tss_t key);
void *tss_get(tss_t key);
int tss_set(tss_t key, void *value);

#ifdef __cplusplus
}
#endif
