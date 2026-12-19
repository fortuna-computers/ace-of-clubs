#include <string.h>

#include "audio.h"
#include "clock.h"
#include "config.h"
#include "drivers/ds1307.h"
#include "drivers/i2c.h"
#include "drivers/i2s_out.h"
#include "drivers/gpu.h"
#include "drivers/sd.h"
#include "drivers/tty.h"
#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "fs.h"
#include "gfx.h"
#include "ipc.h"
#include "kshell.h"
#include "net.h"
#include "proc.h"

static void say(tty_t *tty, const char *text)
{
    tty_write(tty, text, strlen(text));
}

static const char *TAG = "boot";

#define INIT_PATH "/sys/init"

void app_main(void)
{
    ESP_ERROR_CHECK(tty_init());
    tty_t *tty = tty_get(TTY_UART);

    // Only the bus and pins; then the card, if there is one, goes to
    // terminal mode (a program may have left it in graphics mode before a
    // reset), where it shows the UART terminal. A missing card is no error.
    if (gpu_init() != ESP_OK)
        say(tty, "Graphics card link setup failed (see the debug console)\n");
    gfx_init();

    // Clear the screen and home the cursor, hiding the boot ROM's lines.
    say(tty, "\033[2J\033[H");

    // The real-time clock sets the system clock; if it was never set (a new
    // chip, or a dead coin cell), ask for the date and time now.
    if (i2c_init() != ESP_OK)
        say(tty, "I2C bus setup failed (see the debug console)\n");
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

    if (i2s_out_init() != ESP_OK)
        say(tty, "Audio output setup failed (see the debug console)\n");

    if (fs_mount_root() != ESP_OK)
        say(tty, "Root directory / not mounted (see the debug console)\n");
    if (fs_mount_rom() != ESP_OK) {
        say(tty, "ROM disk not mounted: ");
        say(tty, fs_rom_error());
        say(tty, "\n");
    }
    if (ipc_init() != 0)
        say(tty, "Message queue directory /mq not mounted (see the debug console)\n");

    // The computer boots without the SD card; the error is shown, not fatal.
    if (sd_init() != ESP_OK)
        say(tty, "SD card bus setup failed (see the debug console)\n");
    else if (sd_present() && fs_mount_sd() != ESP_OK)
        say(tty, "SD card not mounted (see the debug console; kshell: mount)\n");
    clock_apply_zone();   // clock.utc_offset may live on the card
    gfx_apply_clock_setting();   // gpu.clock_khz may live on the card

    // After the card: the saved volume is read from it.
    if (audio_init() != ESP_OK)
        say(tty, "Audio mixer not started (see the debug console)\n");

    // After the card, so its settings (wifi.enabled, wifi.hostname) count.
    // Connecting goes on in the background.
    if (net_init() != ESP_OK)
        say(tty, "Wi-Fi did not start (see the debug console)\n");

    proc_init();
    if (kshell_init() != ESP_OK)
        say(tty, "kshell could not be set up (see the debug console)\n");

    // Test mode survives power-off (NVS): say so, or a board left in it by a
    // killed board run looks broken (session = sh, no WM, no services).
    if (config_test_mode()) {
        static const char msg[] =
            "Test mode is on: /sd/etc/system.conf is ignored, session = sh (kshell: testmode off)";
        ESP_LOGW(TAG, "%s", msg);
        say(tty, msg);
        say(tty, "\n");
    }

    // init (/sys/init) is process 1: it starts the shell. Without it, the
    // computer is still usable from kshell.
    static char *const init_argv[] = { INIT_PATH, NULL };
    int pid = proc_spawn_file(INIT_PATH, 1, init_argv, tty, NULL, PROC_PGID_INHERIT);
    if (pid < 0) {
        ESP_LOGE(TAG, "%s did not start: %s", INIT_PATH, strerror(-pid));
        say(tty, INIT_PATH " did not start (see the debug console); starting kshell\n");
        kshell_enter();
    }
}
