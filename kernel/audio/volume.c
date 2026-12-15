// The master volume's and the speaker's files, and the task that saves them once
// they stop changing, so a slider can set the volume on every drag step.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "audio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mix.h"
#include "volume.h"

#define TAG "audio"
#define VAR_DIR       "/sd/var"
#define SAVE_QUIET_MS 1000

static TaskHandle_t save_task;
static int (*get_volume)(void);
static int (*get_speaker)(void);
static int last_saved, last_speaker;
static volatile uint32_t saves, save_errors;

int volume_load(void)
{
    FILE *f = fopen(AUDIO_VOLUME_FILE, "r");
    if (f == NULL)
        return AUDIO_VOLUME_DEFAULT;
    char line[16] = "";
    if (fgets(line, sizeof line, f) == NULL)
        line[0] = '\0';
    fclose(f);
    int v = mix_parse_volume(line);
    if (v < 0) {
        ESP_LOGW(TAG, "%s: not a volume, using %d", AUDIO_VOLUME_FILE, AUDIO_VOLUME_DEFAULT);
        return AUDIO_VOLUME_DEFAULT;
    }
    return v;
}

esp_err_t volume_save(int v)
{
    if (mkdir(VAR_DIR, 0777) != 0 && errno != EEXIST) {
        ESP_LOGW(TAG, "volume not saved to %s: %s", AUDIO_VOLUME_FILE, strerror(errno));
        return ESP_FAIL;
    }
    int fd = open(AUDIO_VOLUME_FILE, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) {
        ESP_LOGW(TAG, "volume not saved to %s: %s", AUDIO_VOLUME_FILE, strerror(errno));
        return ESP_FAIL;
    }
    char text[8];
    int len = snprintf(text, sizeof text, "%d\n", v);
    bool ok = write(fd, text, (size_t)len) == len;
    if (!ok)
        ESP_LOGW(TAG, "volume not saved to %s: write: %s", AUDIO_VOLUME_FILE, strerror(errno));
    if (close(fd) != 0) {
        ESP_LOGW(TAG, "volume not saved to %s: close: %s", AUDIO_VOLUME_FILE, strerror(errno));
        ok = false;
    }
    return ok ? ESP_OK : ESP_FAIL;
}

bool speaker_load(void)
{
    FILE *f = fopen(AUDIO_SPEAKER_FILE, "r");
    if (f == NULL)
        return true;
    char line[16] = "";
    if (fgets(line, sizeof line, f) == NULL)
        line[0] = '\0';
    fclose(f);
    line[strcspn(line, "\r\n")] = '\0';
    if (strcmp(line, "on") == 0)
        return true;
    if (strcmp(line, "off") == 0)
        return false;
    ESP_LOGW(TAG, "%s: not on or off, using on", AUDIO_SPEAKER_FILE);
    return true;
}

esp_err_t speaker_save(bool on)
{
    if (mkdir(VAR_DIR, 0777) != 0 && errno != EEXIST) {
        ESP_LOGW(TAG, "speaker not saved to %s: %s", AUDIO_SPEAKER_FILE, strerror(errno));
        return ESP_FAIL;
    }
    int fd = open(AUDIO_SPEAKER_FILE, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) {
        ESP_LOGW(TAG, "speaker not saved to %s: %s", AUDIO_SPEAKER_FILE, strerror(errno));
        return ESP_FAIL;
    }
    const char *text = on ? "on\n" : "off\n";
    size_t len = strlen(text);
    bool ok = write(fd, text, len) == (ssize_t)len;
    if (!ok)
        ESP_LOGW(TAG, "speaker not saved to %s: write: %s", AUDIO_SPEAKER_FILE, strerror(errno));
    if (close(fd) != 0) {
        ESP_LOGW(TAG, "speaker not saved to %s: close: %s", AUDIO_SPEAKER_FILE, strerror(errno));
        ok = false;
    }
    return ok ? ESP_OK : ESP_FAIL;
}

static void save_loop(void *arg)
{
    (void)arg;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);   // a change
        while (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(SAVE_QUIET_MS)) > 0) {}   // quiet for 1 s
        int v = get_volume();
        if (v != last_saved) {
            if (volume_save(v) == ESP_OK) {
                last_saved = v;
                saves++;
            } else {
                save_errors++;
            }
        }
        int sp = get_speaker();
        if (sp != last_speaker) {
            if (speaker_save(sp == 1) == ESP_OK) {
                last_speaker = sp;
                saves++;
            } else {
                save_errors++;
            }
        }
    }
}

esp_err_t volume_start_saver(int initial, int (*get)(void), int initial_speaker, int (*get_spk)(void))
{
    get_volume = get;
    last_saved = initial;
    get_speaker = get_spk;
    last_speaker = initial_speaker;
    if (xTaskCreate(save_loop, "audio_save", 2560, NULL, 2, &save_task) != pdPASS) {
        ESP_LOGE(TAG, "cannot start the volume and speaker save task");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void volume_changed(void)
{
    if (save_task != NULL)
        xTaskNotifyGive(save_task);
}

uint32_t volume_saves(void) { return saves; }
uint32_t volume_save_errors(void) { return save_errors; }
