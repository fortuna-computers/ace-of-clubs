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

#include "clock.h"
#include "config_parse.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

_Static_assert(CONFIG_NAME_MAX == CONFIG_PARSE_NAME_MAX, "CONFIG_NAME_MAX");
_Static_assert(CONFIG_VALUE_MAX == CONFIG_PARSE_VALUE_MAX, "CONFIG_VALUE_MAX");

#define FILE_MAX (16 * 1024)   // bytes in one layer's file
#define SD_TEMP  CONFIG_SD_PATH ".new"

static const char *TAG = "config";
static _lock_t lock;   // ESP-IDF's newlib lock: set up on first use

// Test mode (task 16.43): the board test battery runs as if the SD card held
// no settings and must not change the card. When the NVS flag is set at
// boot, the SD layer is this text in RAM (TEST_DEFAULT at first) and
// config_set/unset edit it instead of /sd/etc/system.conf. The flag lives in
// NVS because the runner resets the board by pulsing EN, which clears RTC memory.
#define TEST_NS      "config"
#define TEST_KEY     "testmode"
#define TEST_DEFAULT "[init]\nsession = sh\n"   // no window manager, no services
#define TEST_NAME    "(test mode)"

static bool test_mode_known;   // test_mode is read once, on the first call
static bool test_mode;
static char *test_text;        // the RAM layer, malloc'd, NUL-terminated
static size_t test_len;

static esp_err_t test_flag_open(nvs_open_mode_t mode, nvs_handle_t *h)
{
    esp_err_t err = nvs_flash_init();   // already done by net_wifi: then a no-op
    if (err != ESP_OK)
        return err;
    return nvs_open(TEST_NS, mode, h);
}

// Under the lock.
static void test_mode_init(void)
{
    if (test_mode_known)
        return;
    test_mode_known = true;
    nvs_handle_t h;
    uint8_t on = 0;
    if (test_flag_open(NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_u8(h, TEST_KEY, &on) != ESP_OK)
            on = 0;
        nvs_close(h);
    }
    if (on == 0)
        return;
    test_text = strdup(TEST_DEFAULT);
    if (test_text == NULL) {
        ESP_LOGE(TAG, "TEST MODE wanted but out of memory: using /sd/etc/system.conf");
        return;
    }
    test_len = strlen(test_text);
    test_mode = true;
    ESP_LOGW(TAG, "TEST MODE: " CONFIG_SD_PATH " is ignored and never written");
}

bool config_test_mode(void)
{
    _lock_acquire(&lock);
    test_mode_init();
    bool on = test_mode;
    _lock_release(&lock);
    return on;
}

esp_err_t config_test_mode_set(bool on)
{
    nvs_handle_t h;
    esp_err_t err = test_flag_open(NVS_READWRITE, &h);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "test mode flag: %s", esp_err_to_name(err));
        return err;
    }
    err = on ? nvs_set_u8(h, TEST_KEY, 1) : nvs_erase_key(h, TEST_KEY);
    if (err == ESP_ERR_NVS_NOT_FOUND)
        err = ESP_OK;
    if (err == ESP_OK)
        err = nvs_commit(h);
    nvs_close(h);
    return err;
}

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

static esp_err_t parse_layer(config_list_t *list, const char *path,
                             bool from_sd, const char *text, size_t len)
{
    layer_t layer = { .list = list, .path = path, .from_sd = from_sd };
    config_parse(text, len, on_entry, on_bad, &layer);
    return layer.no_mem ? ESP_ERR_NO_MEM : ESP_OK;
}

static esp_err_t load_layer(config_list_t *list, const char *path, bool from_sd)
{
    char *text;
    size_t len;
    esp_err_t err = read_file(path, &text, &len);
    if (err != ESP_OK || text == NULL)
        return err;
    err = parse_layer(list, path, from_sd, text, len);
    free(text);
    return err;
}

// The merged view, under the lock. Freed by the caller (config_list_free).
static esp_err_t load(config_list_t *list)
{
    *list = (config_list_t){ 0 };
    _lock_acquire(&lock);
    test_mode_init();
    esp_err_t err = load_layer(list, CONFIG_ROM_PATH, false);
    if (err == ESP_OK && test_mode)
        err = parse_layer(list, TEST_NAME, true, test_text, test_len);
    else if (err == ESP_OK)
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
    _lock_acquire(&lock);
    test_mode_init();
    struct stat st;
    if (!test_mode && stat("/sd", &st) != 0) {
        _lock_release(&lock);
        return ESP_ERR_NOT_FOUND;
    }
    char *text = NULL;
    size_t len = 0;
    char *out = NULL;
    esp_err_t err = ESP_OK;
    const char *src = test_text;
    if (test_mode) {
        len = test_len;
    } else {
        err = read_file(CONFIG_SD_PATH, &text, &len);
        src = text;
    }
    if (err != ESP_OK)
        goto done;
    out = malloc(config_edit_size(len, section, key, value));
    if (out == NULL) {
        err = ESP_ERR_NO_MEM;
        goto done;
    }
    size_t n = config_edit(src != NULL ? src : "", len, section, key, value, out);
    if (n > FILE_MAX) {
        ESP_LOGW(TAG, "%s: would grow over %d bytes", CONFIG_SD_PATH, FILE_MAX);
        err = ESP_ERR_INVALID_SIZE;
    } else if (test_mode) {
        if (n != test_len || memcmp(out, test_text, n) != 0) {
            char *grown = realloc(out, n + 1);   // keep the edit as the new layer
            if (grown == NULL) {
                err = ESP_ERR_NO_MEM;
            } else {
                grown[n] = '\0';
                free(test_text);
                test_text = grown;
                test_len = n;
                out = NULL;
            }
        }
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

// The time zone is derived from clock.utc_offset: apply it when that changes.
static esp_err_t edit_and_apply(const char *section, const char *key, const char *value)
{
    esp_err_t err = edit_sd(section, key, value);
    if (err == ESP_OK && strcmp(section, "clock") == 0 && strcmp(key, "utc_offset") == 0)
        clock_apply_zone();
    return err;
}

esp_err_t config_set(const char *section, const char *key, const char *value)
{
    if (!names_ok(section, key) || value == NULL || !config_value_ok(value))
        return ESP_ERR_INVALID_ARG;
    return edit_and_apply(section, key, value);
}

esp_err_t config_unset(const char *section, const char *key)
{
    if (!names_ok(section, key))
        return ESP_ERR_INVALID_ARG;
    return edit_and_apply(section, key, NULL);
}
