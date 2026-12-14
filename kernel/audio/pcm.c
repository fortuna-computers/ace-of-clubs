// PCM streams: two slots, each a converter and a ring, served by one mixer
// source. A writer converts into the ring (audio_pcm_write), the mixer adds it
// to the sum. Decisions: DECISIONS "PCM streams as built (11.3c)" in
// .claude/modules/kernel/audio.md.
#include <string.h>

#include "audio.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "pcm.h"
#include "pcm_conv.h"
#include "pcm_ring.h"

#define TAG "pcm"
#define SCRATCH_FRAMES 256   // output frames converted per step in a write

enum { SLOT_FREE, SLOT_OPEN, SLOT_DRAINING };

struct audio_pcm {
    int               state;      // SLOT_*, atomic
    pcm_ring_t        ring;
    pcm_conv_t        conv;       // under mutex
    int16_t           scratch[2 * SCRATCH_FRAMES];   // under mutex
    SemaphoreHandle_t mutex;      // the producer side: two threads may share a stream
    void            (*hook)(void *arg);   // under lock
    void             *hook_arg;
    bool              played;     // mixer only: a block has been served since open
};

static struct audio_pcm slots[AUDIO_PCM_STREAMS];
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;   // slot taking, hooks
static bool ready;
static volatile uint32_t underruns;   // mixer writes, anyone reads

static void run_hook(struct audio_pcm *s)
{
    portENTER_CRITICAL(&lock);
    void (*h)(void *) = s->hook;
    void *arg = s->hook_arg;
    portEXIT_CRITICAL(&lock);
    if (h != NULL)
        h(arg);
}

static bool pcm_fill(int32_t *acc, size_t nframes)
{
    bool active = false;
    for (int i = 0; i < AUDIO_PCM_STREAMS; i++) {
        struct audio_pcm *s = &slots[i];
        int state = __atomic_load_n(&s->state, __ATOMIC_ACQUIRE);
        if (state == SLOT_FREE)
            continue;
        size_t before = pcm_ring_space(&s->ring);
        size_t n = pcm_ring_pop_add(&s->ring, acc, nframes);
        if (n == 0 && state == SLOT_DRAINING) {
            __atomic_store_n(&s->state, SLOT_FREE, __ATOMIC_RELEASE);
            run_hook(s);
            continue;
        }
        if (state == SLOT_OPEN && s->played && n < nframes)
            underruns += (uint32_t)(nframes - n);
        if (n > 0) {
            s->played = true;
            active = true;
        }
        size_t after = before + n;
        if (before < AUDIO_PCM_FRAMES / 4 && after >= AUDIO_PCM_FRAMES / 4)
            run_hook(s);
    }
    return active;
}

esp_err_t pcm_add_source(void)
{
    if (slots[0].ring.buf == NULL) {
        for (int i = 0; i < AUDIO_PCM_STREAMS; i++) {
            int16_t *buf = heap_caps_malloc(sizeof(int16_t) * 2 * AUDIO_PCM_FRAMES, MALLOC_CAP_SPIRAM);
            slots[i].mutex = xSemaphoreCreateMutex();
            if (buf == NULL || slots[i].mutex == NULL || !pcm_ring_init(&slots[i].ring, buf, AUDIO_PCM_FRAMES)) {
                ESP_LOGE(TAG, "no memory for the stream rings");
                return ESP_ERR_NO_MEM;
            }
        }
    }
    return audio_add_source("pcm", pcm_fill);
}

void pcm_init(void)
{
    ready = true;
    ESP_LOGI(TAG, "pcm: %d streams, %d frames each", AUDIO_PCM_STREAMS, AUDIO_PCM_FRAMES);
}

int pcm_open_count(void)
{
    int n = 0;
    for (int i = 0; i < AUDIO_PCM_STREAMS; i++)
        if (__atomic_load_n(&slots[i].state, __ATOMIC_ACQUIRE) != SLOT_FREE)
            n++;
    return n;
}

uint32_t pcm_underrun_count(void)
{
    return underruns;
}

esp_err_t audio_pcm_open(uint32_t rate, int bits, int channels, audio_pcm_t **out)
{
    if (out == NULL) {
        ESP_LOGW(TAG, "audio_pcm_open: NULL out");
        return ESP_ERR_INVALID_ARG;
    }
    if (!ready) {
        ESP_LOGW(TAG, "audio_pcm_open(%u, %d, %d): the mixer is not running", (unsigned)rate, bits, channels);
        return ESP_ERR_INVALID_STATE;
    }
    pcm_conv_t conv;
    if (!pcm_conv_init(&conv, rate, bits, channels)) {
        ESP_LOGW(TAG, "audio_pcm_open(%u, %d, %d): rate must be %d..%d, bits 8 or 16, channels 1 or 2",
                 (unsigned)rate, bits, channels, PCM_RATE_MIN, PCM_RATE_MAX);
        return ESP_ERR_INVALID_ARG;
    }
    for (int i = 0; i < AUDIO_PCM_STREAMS; i++) {
        struct audio_pcm *s = &slots[i];
        portENTER_CRITICAL(&lock);
        bool took = __atomic_load_n(&s->state, __ATOMIC_ACQUIRE) == SLOT_FREE;
        if (took) {
            s->conv = conv;
            pcm_ring_reset(&s->ring);
            s->hook = NULL;
            s->hook_arg = NULL;
            s->played = false;
            __atomic_store_n(&s->state, SLOT_OPEN, __ATOMIC_RELEASE);
        }
        portEXIT_CRITICAL(&lock);
        if (took) {
            *out = s;
            return ESP_OK;
        }
    }
    ESP_LOGW(TAG, "audio_pcm_open(%u, %d, %d): both streams are busy", (unsigned)rate, bits, channels);
    return ESP_ERR_NOT_FOUND;
}

size_t audio_pcm_write(audio_pcm_t *s, const void *buf, size_t len)
{
    if (s == NULL || buf == NULL)
        return 0;
    xSemaphoreTake(s->mutex, portMAX_DELAY);
    size_t total = 0;
    if (__atomic_load_n(&s->state, __ATOMIC_ACQUIRE) == SLOT_OPEN) {
        const uint8_t *in = buf;
        while (total < len) {
            size_t room = pcm_ring_space(&s->ring);
            if (room > SCRATCH_FRAMES)
                room = SCRATCH_FRAMES;
            if (room == 0)
                break;
            size_t used = 0;
            size_t n = pcm_conv_run(&s->conv, in + total, len - total, &used, s->scratch, room);
            if (n > 0)
                pcm_ring_push(&s->ring, s->scratch, n);
            total += used;
            if (n == 0 && used == 0)
                break;
        }
    }
    xSemaphoreGive(s->mutex);
    if (total > 0)
        audio_wake();
    return total;
}

size_t audio_pcm_space(const audio_pcm_t *s)
{
    return s == NULL ? 0 : pcm_ring_space(&s->ring);
}

void audio_pcm_set_space_hook(audio_pcm_t *s, void (*hook)(void *arg), void *arg)
{
    if (s == NULL)
        return;
    portENTER_CRITICAL(&lock);
    s->hook = hook;
    s->hook_arg = arg;
    portEXIT_CRITICAL(&lock);
}

void audio_pcm_close(audio_pcm_t *s)
{
    if (s == NULL)
        return;
    // Wait for a writer in progress, then stop taking writes.
    xSemaphoreTake(s->mutex, portMAX_DELAY);
    if (pcm_ring_queued(&s->ring) == 0) {
        // Nothing to play out, and the mixer has nothing of it in hand.
        __atomic_store_n(&s->state, SLOT_FREE, __ATOMIC_RELEASE);
    } else {
        __atomic_store_n(&s->state, SLOT_DRAINING, __ATOMIC_RELEASE);
        audio_wake();
    }
    xSemaphoreGive(s->mutex);
}
