// The loader on top of Espressif's elf_loader: the file is read through the
// VFS (so /bin and /sd work alike), and every symbol a program names is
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
#include "loader_stack.h"
#include "loader_symbols.h"

static const char *TAG = "loader";

struct loader_image {
    esp_elf_t elf;
    size_t stack_size;   // declared in the file; 0 if none
    char **environ;      // the program's own `environ` (loader_environ)
    uintptr_t code_start;   // where its code runs (instruction bus)
    size_t code_size;
    uintptr_t code_vaddr;   // the ELF file's address for code_start
};

// The image being loaded and, for a module, the program it joins, for
// find_symbol; loads take turns (load_lock), since elf_loader's resolver
// takes no context. missing_name keeps the first name find_symbol could
// not resolve, for loader_load_module's caller.
static loader_image_t *loading;
static const loader_image_t *loading_program;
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

// The only resolver: programs see exactly the symbols in symbols.txt, and a
// module also the functions its program exports (looked up first, as the
// program's own definitions come first on Unix).
// environ is the one variable each program has its own copy of: it points
// at its process's environment, which a single kernel variable cannot do.
static uintptr_t find_symbol(const char *name)
{
    const loader_image_t *program = loading_program != NULL ? loading_program : loading;
    if (strcmp(name, "environ") == 0)
        return (uintptr_t)&program->environ;
    const void *address = NULL;
    if (loading_program != NULL)
        address = loader_find_function(loading_program, name);
    if (address == NULL)
        address = loader_symbol_find(loader_symbols, loader_symbol_count, name);
    if (address == NULL) {
        ESP_LOGE(TAG, "the kernel%s does not export %s",
                 loading_program != NULL ? " or the program" : "", name);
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

// Load the ELF file at path; program is NULL for a program, or the program
// a module joins. On -ENOSYS, missing gets the first name not found.
static int load(const char *path, const loader_image_t *program, loader_image_t **image,
                char *missing, size_t missing_size)
{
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

    loader_image_t *loaded = calloc(1, sizeof *loaded);
    if (loaded == NULL) {
        fclose(source.file);
        return -ENOMEM;
    }
    loaded->stack_size = stack_size;
    const elf_source_t src = {
        .size = source_size, .read = source_read, .close = source_close, .ctx = &source,
    };
    taskENTER_CRITICAL(&load_lock_init);
    if (load_lock == NULL)
        load_lock = xSemaphoreCreateMutexStatic(&load_lock_buf);
    taskEXIT_CRITICAL(&load_lock_init);
    xSemaphoreTake(load_lock, portMAX_DELAY);
    // elf_loader logs each function an image exports at info level: Lua's
    // whole API on every start.
    esp_log_level_set("ELF", ESP_LOG_WARN);
    loading = loaded;
    loading_program = program;
    missing_name[0] = '\0';
    elf_set_symbol_resolver(find_symbol);
    esp_elf_init(&loaded->elf);
    // elf_loader closes the source itself, on success or failure.
    err = esp_elf_relocate_source(&loaded->elf, &src);
    if (missing != NULL && missing_size > 0)
        snprintf(missing, missing_size, "%s", missing_name);
    loading = NULL;
    loading_program = NULL;
    xSemaphoreGive(load_lock);
    if (err != 0) {
        ESP_LOGE(TAG, "%s: cannot load (elf_loader error %d)", path, err);
        esp_elf_deinit(&loaded->elf);
        free(loaded);
        return load_error(err);
    }

    // Constructors and destructors would need running in the process's task
    // (and destructors when it ends); plain C programs have none.
    const esp_elf_t *elf = &loaded->elf;
    if (elf->preinit_count + elf->init_count + elf->fini_count > 0) {
        ESP_LOGE(TAG, "%s: has constructors or destructors, which are not supported", path);
        esp_elf_deinit(&loaded->elf);
        free(loaded);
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
    *image = loaded;
    return 0;
}

int loader_load(const char *path, loader_image_t **image, proc_main_t *entry)
{
    loader_image_t *loaded;
    int err = load(path, NULL, &loaded, NULL, 0);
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

int loader_load_module(const char *path, const loader_image_t *program,
                       loader_image_t **module, char *missing, size_t missing_size)
{
    int err = load(path, program, module, missing, missing_size);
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
    // address mirror); a program with no data has none for it.
    return block_size(image->elf.ptext) + block_size(image->elf.pdata);
}

void loader_free(loader_image_t *image)
{
    if (image == NULL)
        return;
    esp_elf_deinit(&image->elf);
    free(image);
}
