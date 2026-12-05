// A process's fopen: its streams are kept in its record, so the kernel
// closes what it leaves open. Programs can't open files any other way yet
// (open() is not in loader/symbols.txt). Also gathers what an ending process
// left behind (proc_take_leftovers).
#include <errno.h>
#include <stdio_ext.h>

#include "esp_log.h"
#include "proc_own.h"

static const char *TAG = "proc";

FILE *proc_fopen(const char *path, const char *mode)
{
    FILE *f = fopen(path, mode);
    if (f == NULL)
        return NULL;
    // One task uses the stream; without locks it can also be closed for a
    // process stopped by force, whose task may have died holding the lock.
    __fsetlocking(f, FSETLOCKING_BYCALLER);

    proc_rec_t *rec = proc_lock_self();
    size_t slot = 0;
    while (rec != NULL && slot < PROC_FILES_MAX && rec->files[slot] != NULL)
        slot++;
    bool kept = rec != NULL && slot < PROC_FILES_MAX;
    if (kept)
        rec->files[slot] = f;
    proc_unlock();

    if (!kept) {
        if (rec == NULL)
            ESP_LOGE(TAG, "a kernel task called a program's fopen(%s)", path);
        fclose(f);
        errno = EMFILE;
        return NULL;
    }
    return f;
}

// f is closed (or about to be): stop keeping it.
static void forget(FILE *f)
{
    proc_rec_t *rec = proc_lock_self();
    for (size_t i = 0; rec != NULL && i < PROC_FILES_MAX; i++)
        if (rec->files[i] == f)
            rec->files[i] = NULL;
    proc_unlock();
}

int proc_fclose(FILE *f)
{
    forget(f);
    // Not one of its fopen() streams (stdout, say): closed all the same.
    return fclose(f);
}

// newlib's freopen reuses f, so a kept stream stays kept; when it fails,
// f is closed.
FILE *proc_freopen(const char *path, const char *mode, FILE *f)
{
    FILE *g = freopen(path, mode, f);
    if (g == NULL)
        forget(f);
    return g;
}

void proc_take_leftovers(proc_rec_t *rec, proc_leftovers_t *left)
{
    left->bytes = rec->mem.used[MEM_PSRAM] + rec->mem.used[MEM_FAST];
    left->blocks = mem_free_all(&rec->mem);
    left->file_count = 0;
    for (size_t i = 0; i < PROC_FILES_MAX; i++) {
        if (rec->files[i] != NULL)
            left->files[left->file_count++] = rec->files[i];
        rec->files[i] = NULL;
    }
    if (left->blocks > 0 || left->file_count > 0)
        ESP_LOGI(TAG, "%d %s left %zu blocks (%zu bytes) and %zu open files; freed and closed",
                 rec->info.pid, rec->info.name, left->blocks, left->bytes, left->file_count);
}

void proc_close_files(const proc_leftovers_t *left)
{
    for (size_t i = 0; i < left->file_count; i++)
        if (fclose(left->files[i]) != 0)
            ESP_LOGW(TAG, "closing a file a process left open: errno %d", errno);
}
