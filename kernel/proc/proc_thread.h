// Threads of a process: the mechanism in proc.c, used by the pthread and
// C11 calls programs see (proc_thread.c, proc_sync.c, proc_c11.c). Private
// to the proc module.
//
// Each thread is a FreeRTOS task listed in its process's record
// (rec->tasks), so every proc_ call made from it acts on its process. A
// process has at most PROC_THREADS_MAX, and all of them together
// PROC_THREADS_TOTAL; a joinable thread that ended counts until joined.
// Thread ids (pthread_t) grow from 1 and are not reused soon; 0 is none.
//
// Errors are negative errno values.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include "proc_table.h"

typedef void *(*proc_thread_entry_t)(void *arg);

// Start entry(arg) in a new thread of the calling process, with a stack of
// stack_size bytes (0: main's size; less than 8 KB: 8 KB). detached: its
// record is freed when it ends, and it can't be joined. Stores its id in
// *id. Returns 0, -EAGAIN (a thread limit), -EINVAL (stack_size over
// PROC_STACK_MAX), -ENOMEM, or -ESRCH for a kernel task.
int proc_thread_create(proc_thread_entry_t entry, void *arg, size_t stack_size,
                       bool detached, unsigned *id);

// End the calling thread with result (for proc_thread_join). The last
// thread to end ends the process, with exit code 0. Key destructors are
// the caller's job (proc_pthread_exit).
void proc_thread_end(void *result) __attribute__((noreturn));

// proc_thread.c: pthread_exit(): run the calling thread's key destructors,
// then proc_thread_end. Also what a thread returning from its start
// function does.
void proc_pthread_exit(void *result) __attribute__((noreturn));

// Wait for the calling process's thread id to end, store what it ended
// with in *result (if not NULL) and free its record. Returns 0, -ESRCH (no
// such thread in this process), -EINVAL (detached, or another thread
// already joins it), -EDEADLK (the caller itself). Ends the caller here if
// its process is stopped meanwhile.
int proc_thread_join(unsigned id, void **result);

// Make the calling process's thread id detached (freed as it ends; freed
// now if it already ended). Returns 0, -ESRCH, -EINVAL (already detached,
// or being joined).
int proc_thread_detach(unsigned id);

// The calling thread's id; 0 for a kernel task.
unsigned proc_thread_self(void);

// The calling thread's key values (PROC_KEYS_MAX of them); NULL for a
// kernel task. Only the thread itself reads or writes them.
void **proc_thread_values(void);

// Set key to NULL in every thread of rec (a key being created). Called with
// the lock held (proc_lock_self).
void proc_thread_clear_key_locked(proc_rec_t *rec, int key);

// The calling thread's wake semaphore (a FreeRTOS binary semaphore), for
// waits another thread ends by giving it (condition variables). NULL for a
// kernel task.
void *proc_thread_wake(void);

// True when the calling thread should stop: its process was asked to stop,
// or another of its threads is ending it. A wait that sees it undoes what
// it must, then calls proc_io_check(), which ends the thread.
bool proc_stop_asked(void);

// The FreeRTOS ticks from now to the CLOCK_REALTIME time abstime (0 if
// past), for the timed waits. Returns -EINVAL for a bad abstime.
int proc_ticks_until(const struct timespec *abstime, unsigned *ticks);

// How often the waits in the thread calls check proc_stop_asked.
#define PROC_WAIT_STEP_MS 100

// The processor time the calling process's running threads have used, in
// microseconds (FreeRTOS's run-time counters). Threads that ended no
// longer count.
uint64_t proc_cpu_time_us(void);
