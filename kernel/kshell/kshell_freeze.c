// Entering kshell: freezing the computer while kshell runs, and resuming it.
//
// kshell is a kernel task at the top priority, pinned to core 0, waiting for
// a request (kshell_enter, the BOOT button). Entering wakes two hog tasks,
// one pinned per core, that spin one priority below kshell: no other task
// gets CPU time, and none is suspended or otherwise touched, so on exit each
// goes on exactly where it stopped. Interrupts keep running (SD, SPI, I2C).
//
// A lock held by a frozen task is no deadlock: when kshell blocks on it,
// priority inheritance lifts the holder above the hogs until it lets go.
// While kshell is blocked, the core-0 hog keeps everything else frozen.
#include "kshell.h"

#include <stdatomic.h>
#include <stdbool.h>
#include <string.h>

#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "gfx.h"
#include "kshell_con.h"
#include "kshell_proc.h"
#include "kshell_session.h"
#include "sdkconfig.h"

static const char *TAG = "kshell";

#define BOOT_BUTTON   GPIO_NUM_0   // the DevKit's BOOT button, low when pressed
#define KSHELL_PRIO   (configMAX_PRIORITIES - 1)
#define HOG_PRIO      (configMAX_PRIORITIES - 2)
#define KSHELL_CORE   0
#define KSHELL_STACK  8192
#define HOG_STACK     1536
#define CORES         2

// Alternate screen on and off (xterm): kshell draws on a screen of its own,
// and leaving it brings back what was there.
#define ALT_SCREEN_ON  "\033[?1049h\033[H"
#define ALT_SCREEN_OFF "\033[?1049l"

// Static, so entering kshell needs no memory.
static StaticTask_t kshell_tcb;
static StackType_t kshell_stack[KSHELL_STACK];
static StaticTask_t hog_tcb[CORES];
static StackType_t hog_stack[CORES][HOG_STACK];

static TaskHandle_t kshell_task_handle;
static TaskHandle_t hogs[CORES];
static atomic_bool frozen;            // the hogs spin while it is set
static atomic_bool hog_spinning[CORES];

static void hog_task(void *arg)
{
    int core = (int)(intptr_t)arg;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        hog_spinning[core] = true;
        while (frozen)
            ;
        hog_spinning[core] = false;
    }
}

// The task watchdog's idle check: idle tasks starve while frozen.
static void watch_idle_tasks(bool on)
{
    uint32_t mask = 0;
    if (on) {
#if CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU0
        mask |= 1u << 0;
#endif
#if CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU1
        mask |= 1u << 1;
#endif
    }
    const esp_task_wdt_config_t config = {
        .timeout_ms = CONFIG_ESP_TASK_WDT_TIMEOUT_S * 1000,
        .idle_core_mask = mask,
#if CONFIG_ESP_TASK_WDT_PANIC
        .trigger_panic = true,
#endif
    };
    esp_err_t err = esp_task_wdt_reconfigure(&config);
    if (err != ESP_OK)
        ESP_LOGE(TAG, "task watchdog idle check not turned %s: %s", on ? "on" : "off",
                 esp_err_to_name(err));
}

static void say(const char *text)
{
    kshell_write(text, strlen(text));
}

static void freeze(void)
{
    frozen = true;
    for (int i = 0; i < CORES; i++)
        xTaskNotifyGive(hogs[i]);
    // The other core's hog preempts whatever runs there; wait until it
    // does. Ours runs only when kshell blocks: that is its job.
    while (!hog_spinning[1 - KSHELL_CORE])
        ;
    watch_idle_tasks(false);
    ESP_LOGI(TAG, "entered; the computer is frozen");
}

static void resume(void)
{
    frozen = false;
    watch_idle_tasks(true);
    ESP_LOGI(TAG, "left; the computer goes on");
}

static void session(void)
{
    freeze();
    kshell_con_start();
    // Programs may have left the graphics card in graphics mode.
    // gfx's lock: a program's write frozen half-way finishes first.
    gfx_terminal_mode();
    say(ALT_SCREEN_ON);
    kshell_session();
    say(ALT_SCREEN_OFF);
    kshell_con_stop();
    resume();
    // Tell a program drawing on the card that kshell switched it to
    // terminal mode (an info event), so it can switch back and redraw.
    gfx_kshell_left();
    // Requests made while kshell ran (the button bouncing, sh's kshell
    // typed during the session) are dropped; new ones from here on count.
    ulTaskNotifyTake(pdTRUE, 0);
    // Things that need the world running, like a process's tasks running
    // to their end. This may wait a while (a busy process is stopped by
    // force after a short wait).
    kshell_apply_kills();
}

static void kshell_task(void *arg)
{
    (void)arg;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        session();
    }
}

static void IRAM_ATTR boot_button_isr(void *arg)
{
    (void)arg;
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(kshell_task_handle, &woken);
    portYIELD_FROM_ISR(woken);
}

static esp_err_t boot_button_init(void)
{
    const gpio_config_t config = {
        .pin_bit_mask = 1ull << BOOT_BUTTON,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .intr_type = GPIO_INTR_NEGEDGE,
    };
    esp_err_t err = gpio_config(&config);
    if (err != ESP_OK)
        return err;
    err = gpio_install_isr_service(0);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE)   // already installed (gpu)
        return err;
    return gpio_isr_handler_add(BOOT_BUTTON, boot_button_isr, NULL);
}

esp_err_t kshell_init(void)
{
    if (kshell_task_handle != NULL) {
        ESP_LOGE(TAG, "kshell_init called twice");
        return ESP_ERR_INVALID_STATE;
    }
    for (int i = 0; i < CORES; i++)
        hogs[i] = xTaskCreateStaticPinnedToCore(hog_task, i == 0 ? "kshell_hog0" : "kshell_hog1",
                                                HOG_STACK, (void *)(intptr_t)i, HOG_PRIO,
                                                hog_stack[i], &hog_tcb[i], i);
    kshell_task_handle = xTaskCreateStaticPinnedToCore(kshell_task, "kshell", KSHELL_STACK, NULL,
                                                       KSHELL_PRIO, kshell_stack, &kshell_tcb,
                                                       KSHELL_CORE);
    // Without the button kshell is still reachable from sh.
    esp_err_t err = boot_button_init();
    if (err != ESP_OK)
        ESP_LOGE(TAG, "BOOT button (GPIO %d) not set up: %s", BOOT_BUTTON, esp_err_to_name(err));
    return ESP_OK;
}

void kshell_enter(void)
{
    if (kshell_task_handle == NULL) {
        ESP_LOGE(TAG, "kshell_enter before kshell_init");
        return;
    }
    xTaskNotifyGive(kshell_task_handle);
}
