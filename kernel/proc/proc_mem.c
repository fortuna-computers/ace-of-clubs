// A process's malloc: blocks tracked in its record (mem.h), so the kernel
// frees what it leaves behind. The table lock guards the lists: a process
// stopped by force can't be cut off halfway through a list update.
#include <errno.h>
#include <stdint.h>
#include <string.h>

#include "esp_log.h"
#include "proc_own.h"

static const char *TAG = "proc";

// A program freed memory it does not own: end it, like C's abort().
static void __attribute__((noreturn)) bad_pointer(proc_rec_t *rec, const char *what, void *ptr)
{
    ESP_LOGE(TAG, "%d %s: %s(%p): not a block it allocated; ending it",
             rec->info.pid, rec->info.name, what, ptr);
    proc_unlock();
    proc_exit(PROC_EXIT_ABORTED);
}

static void *alloc(mem_kind_t kind, size_t size)
{
    proc_rec_t *rec = proc_lock_self();
    void *p = NULL;
    if (rec != NULL)
        p = mem_alloc(&rec->mem, kind, size);
    else
        ESP_LOGE(TAG, "a kernel task called a program's malloc");
    proc_unlock();
    if (p == NULL)
        errno = ENOMEM;
    return p;
}

void *proc_malloc(size_t size)
{
    return alloc(MEM_PSRAM, size);
}

void *proc_malloc_fast(size_t size)
{
    return alloc(MEM_FAST, size);
}

void *proc_calloc(size_t count, size_t size)
{
    if (size != 0 && count > SIZE_MAX / size) {
        errno = ENOMEM;
        return NULL;
    }
    void *p = proc_malloc(count * size);
    if (p != NULL)
        memset(p, 0, count * size);
    return p;
}

void *proc_realloc(void *ptr, size_t size)
{
    proc_rec_t *rec = proc_lock_self();
    if (rec == NULL) {
        proc_unlock();
        ESP_LOGE(TAG, "a kernel task called a program's realloc");
        errno = ENOMEM;
        return NULL;
    }
    if (ptr != NULL && !mem_owns(&rec->mem, ptr))
        bad_pointer(rec, "realloc", ptr);
    void *p = mem_realloc(&rec->mem, ptr, size);
    proc_unlock();
    if (p == NULL)
        errno = ENOMEM;
    return p;
}

void proc_free(void *ptr)
{
    if (ptr == NULL)
        return;
    proc_rec_t *rec = proc_lock_self();
    if (rec == NULL) {
        proc_unlock();
        ESP_LOGE(TAG, "a kernel task called a program's free(%p)", ptr);
        return;
    }
    if (mem_release(&rec->mem, ptr) != 0)
        bad_pointer(rec, "free", ptr);
    proc_unlock();
}

char *proc_strdup(const char *s)
{
    size_t size = strlen(s) + 1;
    char *copy = proc_malloc(size);
    if (copy != NULL)
        memcpy(copy, s, size);
    return copy;
}
