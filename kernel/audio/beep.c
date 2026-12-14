// The system beep: a mixer source, the program call's kernel side (audio_beep)
// and the card's BEEP line (DECISIONS "Audio API and beep (11.3a)").
#include "audio.h"
#include "beep.h"
#include "beep_gen.h"
#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_log.h"

#define TAG "beep"
#define PIN_BEEP GPIO_NUM_38   // from the card: a rising edge = play the bell

static beep_gen_t gen;
static bool ready;                      // audio_init succeeded
// audio_beep (any task or the ISR) only increments `requests`; the mixer task
// only reads it and owns `gen`. One writer each way, so no lock: a lost
// increment under a race still leaves the counter different from `seen`.
static volatile uint32_t requests;
static uint32_t seen;
static volatile uint32_t played;        // audio_beep calls that played

static bool beep_fill(int32_t *acc, size_t nframes)
{
    uint32_t r = requests;
    if (r != seen) {
        seen = r;
        beep_gen_start(&gen);
    }
    return beep_gen_fill(&gen, acc, nframes);
}

esp_err_t audio_beep(void)
{
    if (!ready)
        return ESP_ERR_INVALID_STATE;
    requests++;
    played++;
    audio_wake();
    return ESP_OK;
}

uint32_t beep_count(void)
{
    return played;
}

static void IRAM_ATTR beep_isr(void *arg)
{
    (void)arg;
    audio_beep();
}

esp_err_t beep_add_source(void)
{
    beep_gen_init_table();
    beep_gen_init(&gen);
    return audio_add_source("beep", beep_fill);
}

void beep_init(void)
{
    ready = true;
    // The card leaves BEEP floating while it resets; the pull-down keeps it silent.
    gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << PIN_BEEP,
        .mode = GPIO_MODE_INPUT,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
        .intr_type = GPIO_INTR_POSEDGE,
    };
    esp_err_t err = gpio_config(&cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "gpio_config(GPIO %d): %s; no BEEP line", PIN_BEEP, esp_err_to_name(err));
        return;
    }
    // The gpu driver may have installed the shared GPIO interrupt service.
    err = gpio_install_isr_service(0);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "gpio_install_isr_service: %s; no BEEP line", esp_err_to_name(err));
        return;
    }
    err = gpio_isr_handler_add(PIN_BEEP, beep_isr, NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "gpio_isr_handler_add(GPIO %d): %s; no BEEP line", PIN_BEEP, esp_err_to_name(err));
        return;
    }
    ESP_LOGI(TAG, "beep: %d Hz %d ms, BEEP line GPIO %d", BEEP_HZ, BEEP_FRAMES * 1000 / AUDIO_RATE,
             PIN_BEEP);
}
