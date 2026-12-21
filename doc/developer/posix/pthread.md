# pthread.h and sched.h

POSIX threads, in the calling process. Threads share the process's memory and descriptors.

## Functions

**Supported:** `pthread_create`, `pthread_join`, `pthread_detach`, `pthread_exit`, `pthread_self`, `pthread_equal`, `sched_yield`, `pthread_attr_init`, `pthread_attr_destroy`, `pthread_attr_setstacksize`, `pthread_attr_getstacksize`, `pthread_attr_setdetachstate`, `pthread_attr_getdetachstate`, `pthread_once`, `pthread_key_create`, `pthread_key_delete`, `pthread_getspecific`, `pthread_setspecific`, `pthread_mutexattr_init`, `pthread_mutexattr_destroy`, `pthread_mutexattr_settype`, `pthread_mutexattr_gettype`, `pthread_mutex_init`, `pthread_mutex_destroy`, `pthread_mutex_lock`, `pthread_mutex_trylock`, `pthread_mutex_timedlock`, `pthread_mutex_unlock`, `pthread_condattr_init`, `pthread_condattr_destroy`, `pthread_cond_init`, `pthread_cond_destroy`, `pthread_cond_signal`, `pthread_cond_broadcast`, `pthread_cond_wait`, `pthread_cond_timedwait`

**Not supported:** `pthread_rwlock_*`, `pthread_barrier_*`, `pthread_spin_*`

## Different from POSIX

- Calls return an errno value, as POSIX says.
- Present but failing with `ENOTSUP`: cancellation (`pthread_cancel`, `pthread_setcancelstate`, `pthread_setcanceltype`, `pthread_testcancel`), `pthread_kill`, `pthread_sigmask`, scheduling attributes (`pthread_attr_setschedparam`, `pthread_attr_setschedpolicy`, `pthread_attr_setinheritsched`, `pthread_attr_setscope`) and caller-provided stacks (`pthread_attr_setstack`).
- When a process ends (by `exit`, a fault or a kill) its other threads are stopped. `exit` waits up to 2 seconds for threads that do not reach a check, so a thread that only computes costs the full 2 seconds.
- `thread_local` variables are not supported: the loader refuses such a program.
- `dlerror()` and the fault record are per process, not per thread.

## Example

See [the threads example](../examples/ex-threads.md).
