// Config: the two layers' files, read on every call and merged
// (config_parse.c does the text). One lock serializes the calls, so a reader
// never sees the SD file between a writer's unlink and rename.
#include "config.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/lock.h>
#include <sys/stat.h>
#include <unistd.h>

#include "config_parse.h"
#include "esp_log.h"

_Static_assert(CONFIG_NAME_MAX == CONFIG_PARSE_NAME_MAX, "CONFIG_NAME_MAX");
_Static_assert(CONFIG_VALUE_MAX == CONFIG_PARSE_VALUE_MAX, "CONFIG_VALUE_MAX");

#define FILE_MAX (16 * 1024)   // bytes in one layer's file
#define SD_TEMP  CONFIG_SD_PATH ".new"

static const char *TAG = "config";
static _lock_t lock;   // ESP-IDF's newlib lock: set up on first use

// Read the whole file at path into a new buffer (*text, freed by the
// caller). A missing file is empty (*text NULL).
static esp_err_t read_file(const char *path, char **text, size_t *len)
{
    *text = NULL;
    *len = 0;
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        if (errno == ENOENT || errno == ENOTDIR || errno == ENODEV)
            return ESP_OK;
        ESP_LOGW(TAG, "%s: %s", path, strerror(errno));
        return ESP_FAIL;
    }
    char *buf = malloc(FILE_MAX + 1);
    if (buf == NULL) {
        close(fd);
        return ESP_ERR_NO_MEM;
    }
    size_t n = 0;
    ssize_t got = 0;
    while (n <= FILE_MAX && (got = read(fd, buf + n, FILE_MAX + 1 - n)) > 0)
        n += (size_t)got;
    int read_errno = errno;
    close(fd);
    if (got < 0) {
        ESP_LOGW(TAG, "%s: %s", path, strerror(read_errno));
        free(buf);
        return ESP_FAIL;
    }
    if (n > FILE_MAX) {
        ESP_LOGW(TAG, "%s: over %d bytes, not read", path, FILE_MAX);
        free(buf);
        return ESP_FAIL;
    }
    *text = buf;
    *len = n;
    return ESP_OK;
}

typedef struct {
    config_list_t *list;
    const char *path;
    bool from_sd;
    bool no_mem;
} layer_t;

static void on_entry(void *ctx, const char *section, const char *key,
                     const char *value)
{
    layer_t *layer = ctx;
    if (!config_list_put(layer->list, section, key, value, layer->from_sd))
        layer->no_mem = true;
}

static void on_bad(void *ctx, int line, const char *why)
{
    layer_t *layer = ctx;
    ESP_LOGW(TAG, "%s:%d: %s; line skipped", layer->path, line, why);
}

static esp_err_t load_layer(config_list_t *list, const char *path, bool from_sd)
{
    char *text;
    size_t len;
    esp_err_t err = read_file(path, &text, &len);
    if (err != ESP_OK || text == NULL)
        return err;
    layer_t layer = { .list = list, .path = path, .from_sd = from_sd };
    config_parse(text, len, on_entry, on_bad, &layer);
    free(text);
    return layer.no_mem ? ESP_ERR_NO_MEM : ESP_OK;
}

// The merged view, under the lock. Freed by the caller (config_list_free).
static esp_err_t load(config_list_t *list)
{
    *list = (config_list_t){ 0 };
    _lock_acquire(&lock);
    esp_err_t err = load_layer(list, CONFIG_ROM_PATH, false);
    if (err == ESP_OK)
        err = load_layer(list, CONFIG_SD_PATH, true);
    _lock_release(&lock);
    if (err != ESP_OK)
        config_list_free(list);
    return err;
}

static bool names_ok(const char *section, const char *key)
{
    return section != NULL && key != NULL && config_name_ok(section)
           && config_name_ok(key);
}

esp_err_t config_has(const char *section, const char *key, bool *found)
{
    if (!names_ok(section, key))
        return ESP_ERR_INVALID_ARG;
    config_list_t list;
    esp_err_t err = load(&list);
    if (err != ESP_OK)
        return err;
    *found = config_list_find(&list, section, key) != NULL;
    config_list_free(&list);
    return ESP_OK;
}

esp_err_t config_get(const char *section, const char *key, const char *dflt,
                     char *buf, size_t size)
{
    if (!names_ok(section, key) || buf == NULL)
        return ESP_ERR_INVALID_ARG;
    if (size == 0)
        return ESP_ERR_INVALID_SIZE;
    config_list_t list;
    esp_err_t err = load(&list);
    if (err != ESP_OK)
        return err;
    const config_item_t *item = config_list_find(&list, section, key);
    const char *value = item != NULL ? item->value : dflt != NULL ? dflt : "";
    if (strlen(value) < size) {
        strcpy(buf, value);
    } else {
        buf[0] = '\0';
        err = ESP_ERR_INVALID_SIZE;
    }
    config_list_free(&list);
    return err;
}

esp_err_t config_entry(size_t i, config_entry_t *entry)
{
    config_list_t list;
    esp_err_t err = load(&list);
    if (err != ESP_OK)
        return err;
    if (i < list.count) {
        const config_item_t *item = &list.items[i];
        strcpy(entry->section, item->section);
        strcpy(entry->key, item->key);
        strcpy(entry->value, item->value);
        entry->from_sd = item->from_sd;
    } else {
        err = ESP_ERR_NOT_FOUND;
    }
    config_list_free(&list);
    return err;
}

static esp_err_t write_file(const char *path, const char *text, size_t len)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) {
        ESP_LOGW(TAG, "%s: %s", path, strerror(errno));
        return ESP_FAIL;
    }
    size_t n = 0;
    while (n < len) {
        ssize_t put = write(fd, text + n, len - n);
        if (put <= 0) {
            ESP_LOGW(TAG, "%s: %s", path, put < 0 ? strerror(errno) : "nothing written");
            close(fd);
            unlink(path);
            return ESP_FAIL;
        }
        n += (size_t)put;
    }
    if (close(fd) != 0) {
        ESP_LOGW(TAG, "%s: %s", path, strerror(errno));
        unlink(path);
        return ESP_FAIL;
    }
    return ESP_OK;
}

// Replace the SD file with text: write it beside, then swap (FatFs's
// rename won't replace a file). A power cut between the unlink and the
// rename leaves only SD_TEMP (OPEN_QUESTIONS).
static esp_err_t replace_sd_file(const char *text, size_t len)
{
    if (mkdir(CONFIG_SD_DIR, 0777) != 0 && errno != EEXIST) {
        ESP_LOGW(TAG, "%s: %s", CONFIG_SD_DIR, strerror(errno));
        return ESP_FAIL;
    }
    esp_err_t err = write_file(SD_TEMP, text, len);
    if (err != ESP_OK)
        return err;
    if (unlink(CONFIG_SD_PATH) != 0 && errno != ENOENT) {
        ESP_LOGW(TAG, "%s: %s", CONFIG_SD_PATH, strerror(errno));
        unlink(SD_TEMP);
        return ESP_FAIL;
    }
    if (rename(SD_TEMP, CONFIG_SD_PATH) != 0) {
        ESP_LOGW(TAG, "%s to %s: %s", SD_TEMP, CONFIG_SD_PATH, strerror(errno));
        return ESP_FAIL;
    }
    return ESP_OK;
}

// Set (value) or remove (NULL) section.key in the SD file.
static esp_err_t edit_sd(const char *section, const char *key, const char *value)
{
    struct stat st;
    if (stat("/sd", &st) != 0)
        return ESP_ERR_NOT_FOUND;

    _lock_acquire(&lock);
    char *text;
    size_t len;
    char *out = NULL;
    esp_err_t err = read_file(CONFIG_SD_PATH, &text, &len);
    if (err != ESP_OK)
        goto done;
    out = malloc(config_edit_size(len, section, key, value));
    if (out == NULL) {
        err = ESP_ERR_NO_MEM;
        goto done;
    }
    size_t n = config_edit(text != NULL ? text : "", len, section, key, value, out);
    if (n > FILE_MAX) {
        ESP_LOGW(TAG, "%s: would grow over %d bytes", CONFIG_SD_PATH, FILE_MAX);
        err = ESP_ERR_INVALID_SIZE;
    } else if (n != len || (n > 0 && memcmp(out, text, n) != 0)) {   // else unchanged
        err = replace_sd_file(out, n);
        if (err == ESP_OK)   // the key only: the value may be a password
            ESP_LOGI(TAG, "%s %s.%s", value != NULL ? "set" : "unset", section, key);
    }
done:
    free(out);
    free(text);
    _lock_release(&lock);
    return err;
}

esp_err_t config_set(const char *section, const char *key, const char *value)
{
    if (!names_ok(section, key) || value == NULL || !config_value_ok(value))
        return ESP_ERR_INVALID_ARG;
    return edit_sd(section, key, value);
}

esp_err_t config_unset(const char *section, const char *key)
{
    if (!names_ok(section, key))
        return ESP_ERR_INVALID_ARG;
    return edit_sd(section, key, NULL);
}
