// The mixer task: policy around the arithmetic in mix.c.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "audio.h"
#include "audio_test.h"
#include "beep.h"
#include "drivers/i2s_out.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mix.h"
#include "pcm.h"

#define TAG "audio"
#define TASK_PRIORITY 10
#define TASK_CORE     1
#define TASK_STACK    4096
#define VAR_DIR       "/sd/var"

static struct {
    const char    *names[AUDIO_MAX_SOURCES];
    mix_fill_fn    fills[AUDIO_MAX_SOURCES];
    size_t         count;
    bool           started;
    TaskHandle_t   task;
    int            volume;        // the target; written by any task, read once a block
    audio_stats_t  stats;         // under lock
} a;

static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;

// Static: 4 KB of stack is too little for them.
static int32_t acc[2 * AUDIO_BLOCK];
static int16_t out[2 * AUDIO_BLOCK];

esp_err_t audio_add_source(const char *name, audio_fill_fn fill)
{
    if (name == NULL || fill == NULL) {
        ESP_LOGE(TAG, "audio_add_source: NULL name or fill");
        return ESP_ERR_INVALID_ARG;
    }
    if (a.started) {
        ESP_LOGE(TAG, "audio_add_source(%s): the mixer is already running", name);
        return ESP_ERR_INVALID_STATE;
    }
    if (a.count == AUDIO_MAX_SOURCES) {
        ESP_LOGE(TAG, "audio_add_source(%s): all %d slots are taken", name, AUDIO_MAX_SOURCES);
        return ESP_ERR_NO_MEM;
    }
    a.names[a.count] = name;
    a.fills[a.count++] = fill;
    return ESP_OK;
}

static void mixer_task(void *arg)
{
    (void)arg;
    mix_state_t st;
    mix_init(&st);
    unsigned long long timeouts = 0;
    for (;;) {
        // Idle until a source says it has sound.
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        portENTER_CRITICAL(&lock);
        a.stats.running = true;
        portEXIT_CRITICAL(&lock);
        // Start from the current volume: no ramp from a stale value.
        st.gain_q16 = mix_volume_gain(a.volume);
        for (;;) {
            bool active = mix_sources(a.fills, a.count, acc, AUDIO_BLOCK);
            if (!active)
                break;
            bool limited = mix_block(&st, acc, out, AUDIO_BLOCK, mix_volume_gain(a.volume));
            esp_err_t err = i2s_out_write(out, AUDIO_BLOCK);
            if (err != ESP_OK) {
                if (timeouts++ % 100 == 0)
                    ESP_LOGW(TAG, "write to the I2S output: %s (%llu so far)",
                             esp_err_to_name(err), timeouts);
            }
            portENTER_CRITICAL(&lock);
            a.stats.blocks++;
            if (limited) a.stats.limited++;
            if (err != ESP_OK) a.stats.timeouts++;
            portEXIT_CRITICAL(&lock);
        }
        portENTER_CRITICAL(&lock);
        a.stats.running = false;
        portEXIT_CRITICAL(&lock);
    }
}

// The saved volume, or the default (a missing file silently, a bad one logged).
static int read_saved_volume(void)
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

static esp_err_t save_volume(int v)
{
    if (mkdir(VAR_DIR, 0777) != 0 && errno != EEXIST) {
        ESP_LOGW(TAG, "%s: %s", VAR_DIR, strerror(errno));
        return ESP_FAIL;
    }
    int fd = open(AUDIO_VOLUME_FILE, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) {
        ESP_LOGW(TAG, "%s: %s", AUDIO_VOLUME_FILE, strerror(errno));
        return ESP_FAIL;
    }
    char text[8];
    int len = snprintf(text, sizeof text, "%d\n", v);
    bool ok = write(fd, text, (size_t)len) == len;
    if (!ok)
        ESP_LOGW(TAG, "%s: write failed: %s", AUDIO_VOLUME_FILE, strerror(errno));
    if (close(fd) != 0) {
        ESP_LOGW(TAG, "%s: close failed: %s", AUDIO_VOLUME_FILE, strerror(errno));
        ok = false;
    }
    return ok ? ESP_OK : ESP_FAIL;
}

esp_err_t audio_init(void)
{
    if (a.started) {
        ESP_LOGE(TAG, "audio_init called twice");
        return ESP_ERR_INVALID_STATE;
    }
    i2s_out_stats_t is;
    i2s_out_stats(&is);
    if (is.rate == 0) {
        ESP_LOGE(TAG, "the I2S output is not up");
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t err = audio_add_source("test", audio_test_fill);
    if (err != ESP_OK)
        return err;
    err = beep_add_source();
    if (err != ESP_OK) {
        a.count--;
        return err;
    }
    err = synth_add_source();
    if (err != ESP_OK) {
        a.count -= 2;
        return err;
    }
    err = pcm_add_source();
    if (err != ESP_OK) {
        a.count -= 3;
        return err;
    }
    a.volume = read_saved_volume();
    a.started = true;
    if (xTaskCreatePinnedToCore(mixer_task, "audio_mix", TASK_STACK, NULL, TASK_PRIORITY,
                                &a.task, TASK_CORE) != pdPASS) {
        a.started = false;
        a.count -= 4;
        ESP_LOGE(TAG, "cannot start the mixer task");
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "mixer: %u sources, volume %d, core %d, priority %d",
             (unsigned)a.count, a.volume, TASK_CORE, TASK_PRIORITY);
    synth_init();
    pcm_init();
    beep_init();   // after the task exists, so an early BEEP edge finds it to wake
    return ESP_OK;
}

void audio_wake(void)
{
    if (a.task == NULL)
        return;
    if (xPortInIsrContext()) {
        BaseType_t woken = pdFALSE;
        vTaskNotifyGiveFromISR(a.task, &woken);
        if (woken)
            portYIELD_FROM_ISR();
    } else {
        xTaskNotifyGive(a.task);
    }
}

esp_err_t audio_set_volume(int v)
{
    if (v < 0 || v > AUDIO_VOLUME_MAX) {
        ESP_LOGW(TAG, "volume %d is out of range 0..%d", v, AUDIO_VOLUME_MAX);
        return ESP_ERR_INVALID_ARG;
    }
    if (v == a.volume)
        return ESP_OK;
    a.volume = v;
    return save_volume(v);
}

int audio_get_volume(void)
{
    return a.volume;
}

void audio_stats(audio_stats_t *out_stats)
{
    if (out_stats == NULL)
        return;
    portENTER_CRITICAL(&lock);
    *out_stats = a.stats;
    portEXIT_CRITICAL(&lock);
    out_stats->volume = a.volume;
    out_stats->beeps = beep_count();
    out_stats->pcm_open = pcm_open_count();
    out_stats->pcm_underruns = pcm_underrun_count();
}
