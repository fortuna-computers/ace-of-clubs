// What a process owns besides its task: memory (proc_mem.c) and files
// (proc_files.c). Private to the proc module.
//
// Programs reach the functions below through loader/symbols.txt (malloc
// means proc_malloc, and so on); they are not part of proc.h.
#pragma once

#include <stddef.h>
#include <stdio.h>

#include "proc_table.h"

// proc.c: lock the table and find the calling process's record (NULL for a
// kernel task). Every call needs a proc_unlock().
proc_rec_t *proc_lock_self(void);
void proc_unlock(void);

// What the kernel took back from an ended process, for its log line.
typedef struct {
    size_t blocks;    // malloc blocks it never freed
    size_t bytes;
    FILE *files[PROC_FILES_MAX];   // streams it left open, to close
    size_t file_count;
} proc_leftovers_t;

// Free rec's memory and take its open streams out of the record (they are
// closed with proc_close_files, outside the table lock: closing can block on
// the SD card). Called with the lock held, once its program no longer runs.
void proc_take_leftovers(proc_rec_t *rec, proc_leftovers_t *left);
void proc_close_files(const proc_leftovers_t *left);

// The program ABI.
void *proc_malloc(size_t size);
void *proc_malloc_fast(size_t size);
void *proc_calloc(size_t count, size_t size);
void *proc_realloc(void *ptr, size_t size);
void proc_free(void *ptr);
char *proc_strdup(const char *s);
FILE *proc_fopen(const char *path, const char *mode);
int proc_fclose(FILE *f);
FILE *proc_freopen(const char *path, const char *mode, FILE *f);
void proc_abort(void) __attribute__((noreturn));
void (*proc_signal(int sig, void (*handler)(int)))(int);
int proc_system(const char *command);
char *proc_setlocale(int category, const char *locale);
FILE *proc_tmpfile(void);
char *proc_tmpnam(char *s);
