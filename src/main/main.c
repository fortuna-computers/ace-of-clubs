#include <string.h>

#include "clock.h"
#include "drivers/ds1307.h"
#include "drivers/gpu.h"
#include "drivers/sd.h"
#include "drivers/tty.h"
#include "esp_err.h"
#include "fs.h"
#include "kshell.h"
#include "proc.h"

static void say(tty_t *tty, const char *text)
{
    tty_write(tty, text, strlen(text));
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

    // Only the bus and pins: nothing is sent, so a missing card is no error.
    if (gpu_init() != ESP_OK)
        say(tty, "Graphics card link setup failed (see the debug console)\n");

    proc_init();
    if (proc_spawn("kshell", kshell_main, 0, NULL, tty) < 0) {
        // kshell needs nothing but the TTY: run it here, without processes.
        say(tty, "kshell could not start as a process (see the debug console)\n");
        kshell_run(tty);
    }
}
