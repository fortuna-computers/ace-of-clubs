// The document view's worker thread (task 18.16.5a): parses and lays out a page away from the
// UI thread, so a big page does not keep the window from answering (the WM takes a program
// that does not answer for 2 s as hung). Internal to the view library.
//
// One thread per process, started by the first job and kept until the process ends. A job
// holds copies of everything it reads; the thread touches no widget. A finished job comes back
// on the UI thread, through a pipe watched with ui_watch_fd, as a call of ui__view_loaded.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "view_internal.h"

typedef struct ui_view_job {
    struct ui_view_job *next;
    // The request (filled by the caller).
    uint32_t view;              // the view's id, not its pointer: the view may be gone on arrival
    uint32_t gen;               // the view's generation when asked; an older one is dropped
    bool html;                  // else Markdown
    char *text;                 // a copy, NUL-terminated; freed with the job
    size_t len;
    char *charset;              // HTML only; NULL: sniff; a copy
    ui_view_lay_params lay;
    // The answer (filled by the worker).
    int err;                    // 0 or an errno
    bool known;                 // HTML: the charset could be decoded
    bool bar;
    ui_view_model doc;
    ui_view_layout layout;
} ui_view_job;

// Queues j (taken over on success) for the worker, and drops the queued jobs of the same view
// (a running one finishes and is dropped on arrival). 0, or -1 and errno: EAGAIN when the
// thread, the pipe or the watch cannot be made.
int ui__view_worker_submit(ui_view_job *j);

// Frees a job and what it holds (the answer too).
void ui__view_job_free(ui_view_job *j);

// Called on the UI thread for each finished job; takes it over (frees it).
void ui__view_loaded(ui_view_job *j);
