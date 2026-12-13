# threads.h

C11 threads: the same objects as POSIX threads, with C11's names and return codes.

## Functions

**Supported:** `thrd_create`, `thrd_join`, `thrd_detach`, `thrd_exit`, `thrd_current`, `thrd_equal`, `thrd_sleep`, `thrd_yield`, `mtx_init`, `mtx_destroy`, `mtx_lock`, `mtx_trylock`, `mtx_timedlock`, `mtx_unlock`, `cnd_init`, `cnd_destroy`, `cnd_signal`, `cnd_broadcast`, `cnd_wait`, `cnd_timedwait`, `tss_create`, `tss_delete`, `tss_get`, `tss_set`, `call_once`

## Notes

The limits are the same as for [pthread.h](pthread.md). `thread_local` is not supported.
