#include <string.h>

#include "clock.h"
#include "drivers/ds1307.h"
#include "drivers/gpu.h"
#include "drivers/sd.h"
#include "drivers/tty.h"
#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "fs.h"
#include "kshell.h"
#include "proc.h"

static void say(tty_t *tty, const char *text)
{
    tty_write(tty, text, strlen(text));
}

static const char *TAG = "boot";

// The graphics card shows the UART terminal only in terminal mode, but it
// may still be in graphics mode (left there by a program, or started that
// way). Drop any half command it holds, then switch it to terminal mode.
// These protocol bytes move to the gpu protocol module (task 9.0.1).
static void card_to_terminal(void)
{
    if (gpu_resync() != ESP_OK || gpu_busy()) {
        ESP_LOGW(TAG, "graphics card busy or missing: not switched to terminal mode");
        return;
    }
    static const uint8_t mode_terminal[] = { 0x01, 0x00 };   // mode switch: terminal
    esp_err_t err = gpu_transfer(mode_terminal, NULL, sizeof mode_terminal);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "graphics card not switched to terminal mode: %s", esp_err_to_name(err));
        return;
    }
    // The card starts its terminal after reading the bytes; text sent over
    // the UART before that is lost.
    vTaskDelay(pdMS_TO_TICKS(100));
}

// kshell runs as process 1, like init on Unix: the programs it starts are
// its children, so it can wait for them.
static int kshell_main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    kshell_run(tty_get(TTY_UART));
    return 0;
}

void app_main(void)
{
    ESP_ERROR_CHECK(tty_init());
    tty_t *tty = tty_get(TTY_UART);

    // Only the bus and pins; the card, if there is one, then gets the
    // terminal mode switch. A missing card is no error.
    if (gpu_init() != ESP_OK)
        say(tty, "Graphics card link setup failed (see the debug console)\n");
    else
        card_to_terminal();

    // Clear the screen and home the cursor, hiding the boot ROM's lines.
    say(tty, "\033[2J\033[H");

    // The real-time clock sets the system clock; if it was never set (a new
    // chip, or a dead coin cell), ask for the date and time now.
    if (ds1307_init() != ESP_OK) {
        say(tty, "Real-time clock not found (see the debug console)\n");
    } else {
        esp_err_t err = clock_load();
        if (err == ESP_ERR_INVALID_STATE) {
            say(tty, "The clock is not set.\n");
            clock_ask(tty);
        } else if (err != ESP_OK) {
            say(tty, "Real-time clock not read (see the debug console)\n");
        }
    }

    if (fs_mount_root() != ESP_OK)
        say(tty, "Root directory / not mounted (see the debug console)\n");
    if (fs_mount_rom() != ESP_OK)
        say(tty, "ROM disk not mounted (see the debug console)\n");

    // The computer boots without the SD card; the error is shown, not fatal.
    if (sd_init() != ESP_OK)
        say(tty, "SD card bus setup failed (see the debug console)\n");
    else if (sd_present() && fs_mount_sd() != ESP_OK)
        say(tty, "SD card not mounted (see the debug console; kshell: mount)\n");

    proc_init();
    if (proc_spawn("kshell", kshell_main, 0, NULL, tty, NULL, PROC_PGID_INHERIT) < 0) {
        // kshell needs nothing but the TTY: run it here, without processes.
        say(tty, "kshell could not start as a process (see the debug console)\n");
        kshell_run(tty);
    }
}
