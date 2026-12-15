// The synthesizer as a mixer source: one core (synth_core.c), a mutex around
// every call and around each block's fill, and the kshell demo scale.
// Every caller is a task (mixer, program calls, the demo's esp_timer task), so
// a mutex does: a spinlock would keep interrupts off for the whole fill.
#include <errno.h>

#include "audio.h"
#include "audio_test.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "synth_core.h"

#define TAG "synth"

static synth_core_t core;
static StaticSemaphore_t lock_buf;
static SemaphoreHandle_t lock;   // created by synth_add_source, before any other call
static bool ready;   // synth_add_source succeeded and the mixer started

static bool synth_fill(int32_t *acc, size_t nframes)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    bool any = synth_core_fill(&core, acc, nframes);
    xSemaphoreGive(lock);
    return any;
}

esp_err_t synth_add_source(void)
{
    lock = xSemaphoreCreateMutexStatic(&lock_buf);
    synth_core_init_table();
    synth_core_init(&core);
    return audio_add_source("synth", synth_fill);
}

void synth_init(void)
{
    ready = true;
}

int synth_play(int owner, int prio, int wave, const synth_adsr_t *env, uint32_t hz, int level)
{
    if (!ready)
        return -ENODEV;
    xSemaphoreTake(lock, portMAX_DELAY);
    int r = synth_core_play(&core, owner, prio, wave, env, hz, level);
    xSemaphoreGive(lock);
    if (r >= 0)
        audio_wake();
    return r;
}

int synth_set(int owner, int handle, uint32_t hz, int level)
{
    if (!ready)
        return -ENODEV;
    xSemaphoreTake(lock, portMAX_DELAY);
    int r = synth_core_set(&core, owner, handle, hz, level);
    xSemaphoreGive(lock);
    return r;
}

int synth_release(int owner, int handle)
{
    if (!ready)
        return -ENODEV;
    xSemaphoreTake(lock, portMAX_DELAY);
    int r = synth_core_release(&core, owner, handle);
    xSemaphoreGive(lock);
    return r;
}

void synth_release_owner(int owner)
{
    if (!ready)
        return;
    xSemaphoreTake(lock, portMAX_DELAY);
    synth_core_release_owner(&core, owner);
    xSemaphoreGive(lock);
}

int synth_busy(void)
{
    if (!ready)
        return 0;
    xSemaphoreTake(lock, portMAX_DELAY);
    int n = synth_core_busy(&core);
    xSemaphoreGive(lock);
    return n;
}

// --- kshell `audio synthtest`: a C major scale, one note every 250 ms ---

static const uint16_t scale_hz[8] = { 262, 294, 330, 349, 392, 440, 494, 523 };
static esp_timer_handle_t demo_timer;
static int demo_next;

static void demo_tick(void *arg)
{
    (void)arg;
    // Attack 5 ms, decay 195 ms to nothing: the note frees itself.
    static const synth_adsr_t env = { .attack_ms = 5, .decay_ms = 195, .release_ms = 0, .sustain = 0 };
    int h = synth_play(0, SYNTH_LOW, SYNTH_SQUARE, &env, scale_hz[demo_next], 50);
    if (h < 0)
        ESP_LOGW(TAG, "synthtest note %d: %d", demo_next, h);
    if (++demo_next >= 8)
        esp_timer_stop(demo_timer);
}

esp_err_t synth_demo_start(void)
{
    if (!ready)
        return ESP_ERR_INVALID_STATE;
    if (demo_timer == NULL) {
        const esp_timer_create_args_t args = { .callback = demo_tick, .name = "synthtest" };
        esp_err_t err = esp_timer_create(&args, &demo_timer);
        if (err != ESP_OK)
            return err;
    }
    esp_timer_stop(demo_timer);   // a demo still running starts over
    demo_next = 0;
    return esp_timer_start_periodic(demo_timer, 250 * 1000);
}
