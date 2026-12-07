// The clean shutdown behind ace_reboot and ace_halt (proc.h): one sequence
// for every caller, each step through the owning module's interface.
#include <errno.h>
#include <stdatomic.h>
#include <string.h>

#include "drivers/tty.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "fs.h"
#include "gfx.h"
#include "net.h"
#include "proc.h"
#include "proc_own.h"

static const char *TAG = "shutdown";

#define TASK_STACK 6144
#define TASK_PRIORITY (tskIDLE_PRIORITY + 2)   // above the processes it ends
#define HALT_MESSAGE "You can turn off the power now."

static atomic_bool started;
static bool rebooting;
static int caller;                 // the calling process, 0: a kernel task

static void __attribute__((noreturn)) idle_forever(void)
{
    for (;;)
        vTaskDelay(portMAX_DELAY);
}

static void steps(void *arg)
{
    (void)arg;
    // Everyone but the caller first, then the caller (it waits for it).
    proc_end_all(caller, PROC_EXIT_KILLED);
    if (caller != 0)
        proc_kill(caller, PROC_EXIT_KILLED);
    if (fs_sd_mounted()) {
        esp_err_t err = fs_unmount_sd(true);
        if (err != ESP_OK)
            ESP_LOGE(TAG, "unmounting /sd: %s", esp_err_to_name(err));
    }
    esp_err_t err = net_wifi_stop();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE)   // INVALID_STATE: Wi-Fi never started
        ESP_LOGE(TAG, "Wi-Fi off: %s", esp_err_to_name(err));
    if (gfx_terminal_mode() != 0)
        ESP_LOGW(TAG, "the graphics card didn't go back to terminal mode");
    if (rebooting) {
        ESP_LOGI(TAG, "restarting");
        esp_restart();
    }
    tty_t *tty = tty_get(TTY_UART);
    if (tty != NULL)
        tty_write(tty, "\n" HALT_MESSAGE "\n", strlen(HALT_MESSAGE) + 2);
    ESP_LOGI(TAG, HALT_MESSAGE);
    idle_forever();
}

int proc_system_shutdown(bool reboot)
{
    if (atomic_exchange(&started, true))
        return -EBUSY;
    ESP_LOGI(TAG, "%s", reboot ? "reboot" : "halt");
    rebooting = reboot;
    caller = proc_self();
    if (xTaskCreate(steps, "shutdown", TASK_STACK, NULL, TASK_PRIORITY, NULL) != pdPASS) {
        ESP_LOGE(TAG, "no memory for the shutdown task");
        atomic_store(&started, false);
        return -ENOMEM;
    }
    if (caller == 0)
        idle_forever();
    // The calling process waits to be ended, as a waiting read would.
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(100));
        proc_io_check();
    }
}
