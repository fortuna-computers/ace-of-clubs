// A process's standard streams: stdio FILEs that read and write its TTY.
#pragma once

#include <stdbool.h>
#include <stdio.h>

#include "drivers/tty.h"

typedef struct proc_stream proc_stream_t;   // a stream's link to its TTY

typedef struct {
    FILE *in, *out, *err;
    proc_stream_t *links[3];
} proc_stdio_t;

// Open the three streams on tty: stdout line-buffered, stderr unbuffered.
// They are used by one task only, so they skip stdio's locks: a process
// ended in the middle of a printf leaves no lock held. Returns false (and
// opens nothing) when memory runs out.
bool proc_stdio_open(proc_stdio_t *s, tty_t *tty);

// Flush and close the streams opened by proc_stdio_open().
void proc_stdio_close(proc_stdio_t *s);

// Cut the streams off their TTY: from now on writes are dropped and reads
// see end of file. For a process stopped by force, whose streams ESP-IDF
// closes when it deletes the task, maybe from the idle task.
void proc_stdio_disconnect(proc_stdio_t *s);

// Provided by proc.c, called before every terminal read and write. It ends
// the calling process if proc_kill() asked it to stop, and returns false
// when the process is already closing its streams after a kill, so its
// leftover output is dropped.
bool proc_io_check(void);
