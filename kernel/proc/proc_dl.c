// dlopen() and friends for programs: a module (a Lua C module, say) is loaded
// into the calling process, one copy per process, and resolved against its
// program's functions, then the kernel's (loader_load_module). The process
// owns its modules: they are freed when it ends, whether or not it closed
// them. Opening a path again gives the same handle and counts one more use.
//
// Only the process's own task opens and closes its modules; the list is
// changed under the table lock anyway, since the process may end (and its
// slot be freed) from another task.
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "loader.h"
#include "path.h"
#include "proc_own.h"

static const char *TAG = "proc";

struct proc_module {
    proc_module_t *next;
    loader_image_t *image;
    size_t size;       // bytes in PSRAM, counted in the process's image_size
    int uses;          // dlopen calls not yet matched by a dlclose
    char path[];       // absolute
};

static void free_modules(proc_module_t *list)
{
    while (list != NULL) {
        proc_module_t *next = list->next;
        loader_free(list->image);
        free(list);
        list = next;
    }
}

bool proc_dl_code_address(const proc_module_t *list, uintptr_t addr, const char **path,
                          uintptr_t *elf_addr)
{
    for (; list != NULL; list = list->next) {
        if (loader_code_address(list->image, addr, elf_addr)) {
            if (path != NULL)
                *path = list->path;
            return true;
        }
    }
    return false;
}

// Set the message dlerror() returns next. Called with the lock held.
static void set_error(proc_rec_t *rec, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vsnprintf(rec->dl_error, sizeof rec->dl_error, format, args);
    va_end(args);
    rec->dl_error_set = true;
}

// Lock the table and find the caller; NULL (unlocked, logged) for a kernel task.
static proc_rec_t *lock_process(const char *call)
{
    proc_rec_t *rec = proc_lock_self();
    if (rec == NULL) {
        proc_unlock();
        ESP_LOGE(TAG, "%s called from a kernel task", call);
    }
    return rec;
}

// The module handle stands for in rec's list, or NULL. Called with the lock held.
static proc_module_t *find_handle(proc_rec_t *rec, const void *handle)
{
    for (proc_module_t *m = rec->modules; m != NULL; m = m->next)
        if (m == handle)
            return m;
    return NULL;
}

static proc_module_t *find_path(proc_rec_t *rec, const char *path)
{
    for (proc_module_t *m = rec->modules; m != NULL; m = m->next)
        if (strcmp(m->path, path) == 0)
            return m;
    return NULL;
}


// mode is accepted and ignored: every name is bound at load (RTLD_NOW), and a
// module's functions are never seen by other modules (RTLD_GLOBAL has no effect).
void *proc_dlopen(const char *path, int mode)
{
    (void)mode;
    char full[PATH_SIZE];
    int err = path == NULL ? -EINVAL : proc_resolve(path, full);
    proc_rec_t *rec = lock_process("dlopen");
    if (rec == NULL)
        return NULL;
    if (path == NULL) {
        set_error(rec, "dlopen(NULL) is not supported");
        proc_unlock();
        return NULL;
    }
    if (err != 0) {
        set_error(rec, "%s: %s", path, strerror(-err));
        proc_unlock();
        return NULL;
    }
    proc_module_t *module = find_path(rec, full);
    if (module != NULL) {
        module->uses++;
        proc_unlock();
        return module;
    }
    loader_image_t *program = rec->image;
    proc_unlock();

    // Loading reads the file: not under the lock.
    module = malloc(sizeof *module + strlen(full) + 1);
    char missing[LOADER_NAME_MAX];
    missing[0] = '\0';
    err = module == NULL ? -ENOMEM
                         : loader_load_module(full, program, &module->image, missing, sizeof missing);

    rec = lock_process("dlopen");
    if (rec == NULL) {   // can't happen: the process is the caller
        if (err == 0)
            loader_free(module->image);
        free(module);
        return NULL;
    }
    if (err != 0) {
        if (err == -ENOSYS)
            set_error(rec, "%s: undefined symbol: %s", full, missing);
        else if (err == -ENOENT && missing[0] != '\0')   // a library it needs
            set_error(rec, "%s (needed by %s)", missing, full);
        else if (err == -ENOEXEC)
            set_error(rec, "%s: not a module this kernel can load", full);
        else
            set_error(rec, "%s: %s", full, strerror(-err));
        ESP_LOGW(TAG, "%d %s: dlopen: %s", rec->info.pid, rec->info.name, rec->dl_error);
        proc_unlock();
        free(module);
        return NULL;
    }
    strcpy(module->path, full);
    module->uses = 1;
    module->size = loader_image_size(module->image);
    module->next = rec->modules;
    rec->modules = module;
    rec->modules_free = free_modules;
    rec->image_size += module->size;
    proc_unlock();
    return module;
}

void *proc_dlsym(void *handle, const char *name)
{
    proc_rec_t *rec = lock_process("dlsym");
    if (rec == NULL)
        return NULL;
    proc_module_t *module = find_handle(rec, handle);
    void *address = NULL;
    if (module == NULL)
        set_error(rec, "dlsym: %p is not a handle dlopen gave", handle);
    else if (name == NULL)
        set_error(rec, "dlsym: no name");
    else if ((address = loader_find_function(module->image, name)) == NULL)
        set_error(rec, "%s: undefined symbol: %s", module->path, name);
    proc_unlock();
    return address;
}

int proc_dlclose(void *handle)
{
    proc_rec_t *rec = lock_process("dlclose");
    if (rec == NULL)
        return -1;
    proc_module_t *module = find_handle(rec, handle);
    if (module == NULL) {
        set_error(rec, "dlclose: %p is not a handle dlopen gave", handle);
        proc_unlock();
        return -1;
    }
    if (--module->uses > 0) {
        proc_unlock();
        return 0;
    }
    for (proc_module_t **link = &rec->modules; *link != NULL; link = &(*link)->next)
        if (*link == module) {
            *link = module->next;
            break;
        }
    rec->image_size -= module->size;
    proc_unlock();
    module->next = NULL;
    free_modules(module);
    return 0;
}

// The message lives in the process's record: it stays as it is until the
// next failing dl* call.
char *proc_dlerror(void)
{
    proc_rec_t *rec = lock_process("dlerror");
    if (rec == NULL)
        return NULL;
    bool set = rec->dl_error_set;
    rec->dl_error_set = false;
    proc_unlock();
    return set ? rec->dl_error : NULL;
}
