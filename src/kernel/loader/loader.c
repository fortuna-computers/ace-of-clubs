// The loader on top of Espressif's elf_loader: the file is read through the
// VFS (so /rom and /sd work alike), and every symbol a program names is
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
#include "freertos/semphr.h"
#include "loader_stack.h"
#include "loader_symbols.h"

static const char *TAG = "loader";

struct loader_image {
    esp_elf_t elf;
    size_t stack_size;   // declared in the file; 0 if none
    char **environ;      // the program's own `environ` (loader_environ)
};

// The image being loaded, for find_symbol; loads take turns (load_lock),
// since elf_loader's resolver takes no context.
static loader_image_t *loading;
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

// The only resolver: programs see exactly the symbols in symbols.txt.
// environ is the one variable each program has its own copy of: it points
// at its process's environment, which a single kernel variable cannot do.
static uintptr_t find_symbol(const char *name)
{
    if (strcmp(name, "environ") == 0)
        return (uintptr_t)&loading->environ;
    const void *address = loader_symbol_find(loader_symbols, loader_symbol_count, name);
    if (address == NULL)
        ESP_LOGE(TAG, "the kernel does not export %s", name);
    return (uintptr_t)address;
}

// elf_loader's error, as one of the codes loader.h promises.
static int load_error(int err)
{
    return err == -ENOMEM || err == -ENOSYS || err == -EIO ? err : -ENOEXEC;
}

int loader_load(const char *path, loader_image_t **image, proc_main_t *entry)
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
    loading = loaded;
    elf_set_symbol_resolver(find_symbol);
    esp_elf_init(&loaded->elf);
    // elf_loader closes the source itself, on success or failure.
    err = esp_elf_relocate_source(&loaded->elf, &src);
    loading = NULL;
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
    if (elf->preinit_count + elf->init_count + elf->fini_count > 0 || elf->entry == NULL) {
        ESP_LOGE(TAG, "%s: %s", path, elf->entry == NULL ? "no entry point"
                 : "has constructors or destructors, which are not supported");
        esp_elf_deinit(&loaded->elf);
        free(loaded);
        return -ENOEXEC;
    }

    ESP_LOGI(TAG, "%s loaded, main at %p", path, (void *)elf->entry);
    *image = loaded;
    *entry = elf->entry;
    return 0;
}

char ***loader_environ(loader_image_t *image)
{
    return &image->environ;
}

size_t loader_stack_size(const loader_image_t *image)
{
    return image->stack_size;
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
