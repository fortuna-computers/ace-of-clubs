// The loader on top of Espressif's elf_loader: the file is read through the
// VFS (so /sys and /sd work alike), and every symbol a program names is
// looked up in our own table only.
#include "loader.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "esp_elf.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "private/elf_platform.h"
#include "freertos/semphr.h"
#include "loader_needed.h"
#include "loader_stack.h"
#include "loader_symbols.h"

static const char *TAG = "loader";

// Libraries one process may hold (16.58).
#define LOADER_LIBS_MAX 16

struct loader_image {
    esp_elf_t elf;
    char *path;          // the file it was loaded from (messages, backtraces)
    bool ready;          // loaded; a library still loading when needed again is a cycle
    size_t stack_size;   // declared in the file; 0 if none
    char **environ;      // the program's own `environ` (loader_environ)
    uintptr_t code_start;   // where its code runs (instruction bus)
    size_t code_size;
    uintptr_t code_vaddr;   // the ELF file's address for code_start
    // The libraries it names (DT_NEEDED), in order, in the process's list.
    loader_image_t *needed[LOADER_NEEDED_MAX];
    int needed_count;
    // A program only: every library of its process (its own and its
    // modules'), in load order (dependencies first); freed with it.
    loader_image_t *libs[LOADER_LIBS_MAX];
    int lib_count;
};

// What is being loaded: the role picks the names it may see (find_symbol).
typedef enum { ROLE_PROGRAM, ROLE_LIBRARY, ROLE_MODULE } role_t;

// The image being loaded, its role and its process's program, for
// find_symbol; loads take turns (load_lock, recursive: a load loads its
// libraries), since elf_loader's resolver takes no context. missing_name keeps the first name find_symbol could
// not resolve, for loader_load_module's caller.
static loader_image_t *loading;
static role_t loading_role;
static loader_image_t *loading_program;
static char missing_name[LOADER_NAME_MAX];
static StaticSemaphore_t load_lock_buf;
static SemaphoreHandle_t load_lock;
static portMUX_TYPE load_lock_init = portMUX_INITIALIZER_UNLOCKED;

typedef struct {
    FILE *file;
    size_t size;
} file_source_t;

static size_t source_size(void *ctx)
{
    return ((file_source_t *)ctx)->size;
}

static int source_read(void *ctx, size_t offset, void *buf, size_t len)
{
    FILE *file = ((file_source_t *)ctx)->file;
    if (fseek(file, (long)offset, SEEK_SET) != 0 || fread(buf, 1, len, file) != len)
        return -EIO;
    return 0;
}

static void source_close(void *ctx)
{
    fclose(((file_source_t *)ctx)->file);
}

// The libraries image may see, breadth-first from its own DT_NEEDED
// entries: its dependencies, theirs, and so on, each once. Returns the count.
static int library_scope(const loader_image_t *image, const loader_image_t **scope)
{
    int count = 0;
    for (int i = 0; i < image->needed_count; i++)
        scope[count++] = image->needed[i];
    for (int next = 0; next < count; next++) {
        const loader_image_t *lib = scope[next];
        for (int i = 0; i < lib->needed_count; i++) {
            bool seen = false;
            for (int j = 0; j < count && !seen; j++)
                seen = scope[j] == lib->needed[i];
            if (!seen && count < LOADER_LIBS_MAX)
                scope[count++] = lib->needed[i];
        }
    }
    return count;
}

// The only resolver. Where each kind of image looks, in order (loader.md
// "Shared libraries (16.58)"): a program and a library in their libraries,
// then the kernel (symbols.txt); a module in the functions its program
// exports (the program's own definitions come first on Unix), then every
// library of the process, then the kernel.
// environ is the one variable each program has its own copy of: it points
// at its process's environment, which a single kernel variable cannot do.
static uintptr_t find_symbol(const char *name)
{
    if (strcmp(name, "environ") == 0 && loading_program != NULL)
        return (uintptr_t)&loading_program->environ;
    const void *address = NULL;
    if (loading_role == ROLE_MODULE) {
        if (loading_program != NULL) {
            address = loader_find_function(loading_program, name);
            for (int i = 0; address == NULL && i < loading_program->lib_count; i++)
                if (loading_program->libs[i]->ready)
                    address = loader_find_function(loading_program->libs[i], name);
        }
    } else {
        const loader_image_t *scope[LOADER_LIBS_MAX];
        int count = library_scope(loading, scope);
        for (int i = 0; address == NULL && i < count; i++)
            address = loader_find_function(scope[i], name);
    }
    if (address == NULL)
        address = loader_symbol_find(loader_symbols, loader_symbol_count, name);
    if (address == NULL) {
        ESP_LOGE(TAG, "%s: %s is in none of its libraries%s and not in the kernel", loading->path,
                 name, loading_role == ROLE_MODULE ? ", not in the program" : "");
        if (missing_name[0] == '\0')
            snprintf(missing_name, sizeof missing_name, "%s", name);
    }
    return (uintptr_t)address;
}

// elf_loader's error, as one of the codes loader.h promises.
static int load_error(int err)
{
    return err == -ENOMEM || err == -ENOSYS || err == -EIO ? err : -ENOEXEC;
}

static int load(const char *path, role_t role, loader_image_t *program, loader_image_t **image,
                char *missing, size_t missing_size);

// The path of a library a DT_NEEDED entry names: /sys/lib/<name>, or the
// name itself when it has a /.
static void library_path(const char *name, char *path, size_t size)
{
    if (strchr(name, '/') != NULL)
        snprintf(path, size, "%s", name);
    else
        snprintf(path, size, "/sys/lib/%s", name);
}

static void forget_library(loader_image_t *program, const loader_image_t *lib)
{
    for (int i = 0; i < program->lib_count; i++) {
        if (program->libs[i] == lib) {
            memmove(&program->libs[i], &program->libs[i + 1],
                    (size_t)(program->lib_count - i - 1) * sizeof program->libs[0]);
            program->lib_count--;
            return;
        }
    }
}

// Load the libraries image names (names[0..count-1]) into program's list,
// or find them there, into image->needed. On -ENOENT, missing gets
// "<name>: not found".
static int load_needed(loader_image_t *image, loader_image_t *program,
                       char (*names)[LOADER_NEEDED_NAME_MAX], int count,
                       char *missing, size_t missing_size)
{
    for (int i = 0; i < count; i++) {
        if (program == NULL) {
            ESP_LOGE(TAG, "%s: needs %s, but its process has no program to hold libraries",
                     image->path, names[i]);
            return -ENOEXEC;
        }
        char lib_path[LOADER_NEEDED_NAME_MAX + sizeof "/sys/lib/"];
        library_path(names[i], lib_path, sizeof lib_path);
        loader_image_t *lib = NULL;
        for (int j = 0; j < program->lib_count && lib == NULL; j++)
            if (strcmp(program->libs[j]->path, lib_path) == 0)
                lib = program->libs[j];
        if (lib != NULL && !lib->ready) {
            ESP_LOGE(TAG, "%s: needs %s, which is still loading: a dependency cycle",
                     image->path, lib_path);
            return -ENOEXEC;
        }
        if (lib == NULL) {
            int err = load(lib_path, ROLE_LIBRARY, program, &lib, missing, missing_size);
            if (err == -ENOENT && missing[0] == '\0') {   // this library, not one it needs
                ESP_LOGE(TAG, "%s: needs %s: not found", image->path, names[i]);
                snprintf(missing, missing_size, "%s: not found", names[i]);
            }
            if (err != 0)
                return err;
        }
        image->needed[image->needed_count++] = lib;
    }
    return 0;
}

static void free_image(loader_image_t *image)
{
    if (image->ready)
        esp_elf_deinit(&image->elf);
    free(image->path);
    free(image);
}

static int load_locked(const char *path, role_t role, loader_image_t *program,
                       loader_image_t **image, char *missing, size_t missing_size);

// One load at a time, its libraries included (the lock is recursive): the
// resolver's globals, and a program's library list, which two threads of
// one process could otherwise change at once through dlopen.
static int load(const char *path, role_t role, loader_image_t *program, loader_image_t **image,
                char *missing, size_t missing_size)
{
    taskENTER_CRITICAL(&load_lock_init);
    if (load_lock == NULL)
        load_lock = xSemaphoreCreateRecursiveMutexStatic(&load_lock_buf);
    taskEXIT_CRITICAL(&load_lock_init);
    xSemaphoreTakeRecursive(load_lock, portMAX_DELAY);
    int err = load_locked(path, role, program, image, missing, missing_size);
    xSemaphoreGiveRecursive(load_lock);
    return err;
}

// Load the ELF file at path in the given role; program is the program of
// the process it joins (for a program: NULL, it is its own). Its libraries
// are loaded first, then the file itself (elf_loader binds names at load).
// missing (missing_size bytes, at least 1) gets, on -ENOSYS, the first name
// not found; on a missing library, "<name>: not found".
static int load_locked(const char *path, role_t role, loader_image_t *program,
                       loader_image_t **image, char *missing, size_t missing_size)
{
    missing[0] = '\0';
    file_source_t source = { .file = fopen(path, "rb") };
    if (source.file == NULL)
        return -errno;
    struct stat st;
    if (fstat(fileno(source.file), &st) != 0 || !S_ISREG(st.st_mode)) {
        fclose(source.file);
        return -ENOEXEC;
    }
    source.size = (size_t)st.st_size;

    size_t stack_size;
    int err = loader_elf_stack_size(source_read, &source, source.size, &stack_size);
    if (err != 0) {
        ESP_LOGE(TAG, "%s: cannot read its program headers (%s)", path, strerror(-err));
        fclose(source.file);
        return err;
    }
    // On the heap: libraries load recursively, on the caller's stack.
    char (*names)[LOADER_NEEDED_NAME_MAX] = malloc(LOADER_NEEDED_MAX * sizeof *names);
    loader_image_t *loaded = calloc(1, sizeof *loaded);
    char *path_copy = strdup(path);
    if (names == NULL || loaded == NULL || path_copy == NULL) {
        free(names);
        free(loaded);
        free(path_copy);
        fclose(source.file);
        return -ENOMEM;
    }
    loaded->path = path_copy;
    loaded->stack_size = stack_size;
    int needed_count;
    err = loader_elf_needed(source_read, &source, source.size, names, &needed_count);
    if (err != 0) {
        ESP_LOGE(TAG, "%s: cannot read the libraries it needs (%s)", path, strerror(-err));
        free(names);
        free_image(loaded);
        fclose(source.file);
        return err;
    }
    if (role == ROLE_PROGRAM)
        program = loaded;
    if (role == ROLE_LIBRARY) {
        if (program->lib_count == LOADER_LIBS_MAX) {
            ESP_LOGE(TAG, "%s: more than %d libraries in one process", path, LOADER_LIBS_MAX);
            free(names);
            free_image(loaded);
            fclose(source.file);
            return -ENOEXEC;
        }
        program->libs[program->lib_count++] = loaded;   // not ready: a cycle shows
    }
    // The file stays open while its libraries load.
    err = load_needed(loaded, program, names, needed_count, missing, missing_size);
    free(names);
    if (err != 0) {
        if (role == ROLE_LIBRARY)
            forget_library(program, loaded);
        free_image(loaded);
        fclose(source.file);
        return err;
    }

    const elf_source_t src = {
        .size = source_size, .read = source_read, .close = source_close, .ctx = &source,
    };
    // elf_loader logs each function an image exports at info level: Lua's
    // whole API on every start.
    esp_log_level_set("ELF", ESP_LOG_WARN);
    loading = loaded;
    loading_role = role;
    loading_program = program;
    missing_name[0] = '\0';
    elf_set_symbol_resolver(find_symbol);
    esp_elf_init(&loaded->elf);
    // elf_loader closes the source itself, on success or failure.
    err = esp_elf_relocate_source(&loaded->elf, &src);
    if (missing_name[0] != '\0')
        snprintf(missing, missing_size, "%s", missing_name);
    loading = NULL;
    loading_program = NULL;
    if (err != 0) {
        ESP_LOGE(TAG, "%s: cannot load (elf_loader error %d)", path, err);
        esp_elf_deinit(&loaded->elf);
        if (role == ROLE_LIBRARY)
            forget_library(program, loaded);
        free_image(loaded);
        return load_error(err);
    }
    loaded->ready = true;

    // Constructors and destructors would need running in the process's task
    // (and destructors when it ends); plain C programs have none.
    const esp_elf_t *elf = &loaded->elf;
    if (elf->preinit_count + elf->init_count + elf->fini_count > 0) {
        ESP_LOGE(TAG, "%s: has constructors or destructors, which are not supported", path);
        if (role == ROLE_LIBRARY)
            forget_library(program, loaded);
        loader_free(loaded);
        return -ENOEXEC;
    }
    // Kept for loader_code_address, which a CPU exception handler calls:
    // it must not call into elf_loader.
    uintptr_t text = (uintptr_t)elf->ptext;
#ifdef CONFIG_ELF_LOADER_CACHE_OFFSET
    text = elf_remap_text(&loaded->elf, text);
#endif
    loaded->code_start = text;
    loaded->code_size = elf->text_alloc_size;
    loaded->code_vaddr = elf->sec[ELF_SEC_TEXT].v_addr;
    if (role == ROLE_LIBRARY)
        ESP_LOGI(TAG, "%s loaded as a library", path);
    *image = loaded;
    return 0;
}

int loader_load(const char *path, loader_image_t **image, proc_main_t *entry)
{
    loader_image_t *loaded;
    char missing[LOADER_NAME_MAX];
    int err = load(path, ROLE_PROGRAM, NULL, &loaded, missing, sizeof missing);
    if (err != 0)
        return err;
    if (loaded->elf.entry == NULL) {
        ESP_LOGE(TAG, "%s: no entry point", path);
        loader_free(loaded);
        return -ENOEXEC;
    }
    ESP_LOGI(TAG, "%s loaded, main at %p", path, (void *)loaded->elf.entry);
    *image = loaded;
    *entry = loaded->elf.entry;
    return 0;
}

int loader_load_module(const char *path, loader_image_t *program,
                       loader_image_t **module, char *missing, size_t missing_size)
{
    char unused[LOADER_NAME_MAX];
    if (missing == NULL || missing_size == 0) {
        missing = unused;
        missing_size = sizeof unused;
    }
    int err = load(path, ROLE_MODULE, program, module, missing, missing_size);
    if (err == 0)
        ESP_LOGI(TAG, "%s loaded as a module", path);
    return err;
}

void *loader_find_function(const loader_image_t *image, const char *name)
{
    const esp_elf_t *elf = &image->elf;
    for (int i = 0; i < elf->num; i++)
        if (strcmp(elf->symtab[i].name, name) == 0)
            return elf->symtab[i].addr;
    return NULL;
}

char ***loader_environ(loader_image_t *image)
{
    return &image->environ;
}

size_t loader_stack_size(const loader_image_t *image)
{
    return image->stack_size;
}

bool loader_code_address(const loader_image_t *image, uintptr_t addr, uintptr_t *elf_addr)
{
    if (image == NULL || addr < image->code_start || addr - image->code_start >= image->code_size)
        return false;
    if (elf_addr != NULL)
        *elf_addr = addr - image->code_start + image->code_vaddr;
    return true;
}

static size_t block_size(void *block)
{
    return block != NULL ? heap_caps_get_allocated_size(block) : 0;
}

size_t loader_image_size(const loader_image_t *image)
{
    // elf_loader keeps code and data in two heap blocks (ESP32-S3: bus
    // address mirror); a program with no data has none for it. A program
    // counts its process's libraries too.
    size_t size = block_size(image->elf.ptext) + block_size(image->elf.pdata);
    for (int i = 0; i < image->lib_count; i++)
        size += loader_image_size(image->libs[i]);
    return size;
}

bool loader_library_code_address(const loader_image_t *program, uintptr_t addr,
                                 const char **path, uintptr_t *elf_addr)
{
    if (program == NULL)
        return false;
    for (int i = 0; i < program->lib_count; i++) {
        const loader_image_t *lib = program->libs[i];
        if (lib->ready && loader_code_address(lib, addr, elf_addr)) {
            if (path != NULL)
                *path = lib->path;
            return true;
        }
    }
    return false;
}

void loader_free(loader_image_t *image)
{
    if (image == NULL)
        return;
    esp_elf_deinit(&image->elf);
    image->ready = false;
    // Its libraries after it, the last loaded first (each may call those
    // loaded before it).
    for (int i = image->lib_count - 1; i >= 0; i--)
        free_image(image->libs[i]);
    free_image(image);
}
