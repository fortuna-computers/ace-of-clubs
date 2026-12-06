// Entering kshell: on request (kshell_enter, ace_kshell for programs, the
// BOOT button), a kernel task starts kshell as a process on its own TTY and
// shows that TTY on the serial terminal. kshell's `exit` shows the everyday
// TTY again, so whatever ran there goes on where it stopped.
//
// The launcher is a kernel task, not the caller, so kshell's parent is the
// kernel (pid 0): it is freed when it ends, and never a child of sh.
#include "kshell.h"

#include <stdatomic.h>
#include <string.h>

#include "driver/gpio.h"
#include "drivers/gpu.h"
#include "drivers/tty.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "proc.h"

static const char *TAG = "kshell";

#define BOOT_BUTTON      GPIO_NUM_0   // the DevKit's BOOT button, low when pressed
#define LAUNCHER_STACK   4096
#define LAUNCHER_PRIO    5            // like the TTY input tasks: answers at once

static TaskHandle_t launcher;
static atomic_bool running;   // a kshell process exists (set by the launcher)

// Alternate screen on and off (xterm): kshell draws on a screen of its own,
// and leaving it brings back what was there.
#define ALT_SCREEN_ON  "\033[?1049h\033[H"
#define ALT_SCREEN_OFF "\033[?1049l"

static void say(tty_t *tty, const char *text)
{
    tty_write(tty, text, strlen(text));
}

static int kshell_main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    tty_t *tty = tty_get(TTY_KSHELL);
    say(tty, ALT_SCREEN_ON);
    kshell_run(tty);
    say(tty, ALT_SCREEN_OFF);
    tty_show(tty_get(TTY_UART));
    running = false;
    ESP_LOGI(TAG, "left; tty%d shown again", TTY_UART);
    return 0;
}

static void start_kshell(void)
{
    if (running) {
        ESP_LOGI(TAG, "already running");
        return;
    }
    // Programs may have left the graphics card in graphics mode.
    esp_err_t err = gpu_terminal_mode();
    if (err != ESP_OK)
        ESP_LOGW(TAG, "graphics card not switched to terminal mode: %s", esp_err_to_name(err));

    tty_t *tty = tty_get(TTY_KSHELL);
    tty_show(tty);
    running = true;
    int pid = proc_spawn("kshell", kshell_main, 0, NULL, tty, NULL, PROC_PGID_INHERIT);
    if (pid < 0) {
        running = false;
        ESP_LOGE(TAG, "could not start as a process (%d); tty%d shown again", pid, TTY_UART);
        say(tty, "kshell could not start (see the debug console)\n");
        tty_show(tty_get(TTY_UART));
        return;
    }
    ESP_LOGI(TAG, "started as pid %d", pid);
}

static void launcher_task(void *arg)
{
    (void)arg;
    for (;;) {
        // Several requests (a bouncing button) count as one.
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        start_kshell();
    }
}

static void IRAM_ATTR boot_button_isr(void *arg)
{
    (void)arg;
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(launcher, &woken);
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
    if (launcher != NULL) {
        ESP_LOGE(TAG, "kshell_init called twice");
        return ESP_ERR_INVALID_STATE;
    }
    if (xTaskCreate(launcher_task, "kshell_launch", LAUNCHER_STACK, NULL,
                    LAUNCHER_PRIO, &launcher) != pdPASS) {
        ESP_LOGE(TAG, "cannot create the launcher task");
        return ESP_ERR_NO_MEM;
    }
    // Without the button kshell is still reachable from sh.
    esp_err_t err = boot_button_init();
    if (err != ESP_OK)
        ESP_LOGE(TAG, "BOOT button (GPIO %d) not set up: %s", BOOT_BUTTON, esp_err_to_name(err));
    return ESP_OK;
}

void kshell_enter(void)
{
    if (launcher == NULL) {
        ESP_LOGE(TAG, "kshell_enter before kshell_init");
        return;
    }
    xTaskNotifyGive(launcher);
}
