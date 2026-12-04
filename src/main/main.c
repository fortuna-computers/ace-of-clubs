#include <string.h>

#include "drivers/sd.h"
#include "drivers/tty.h"
#include "esp_err.h"
#include "fs.h"
#include "kshell.h"

static void say(tty_t *tty, const char *text)
{
    tty_write(tty, text, strlen(text));
}

void app_main(void)
{
    ESP_ERROR_CHECK(tty_init());
    tty_t *tty = tty_get(TTY_UART);

    // Clear the screen and home the cursor, hiding the boot ROM's lines.
    say(tty, "\033[2J\033[H");

    if (fs_mount_rom() != ESP_OK)
        say(tty, "ROM disk not mounted (see the debug console)\n");

    // The computer boots without the SD card; the error is shown, not fatal.
    if (sd_init() != ESP_OK)
        say(tty, "SD card bus setup failed (see the debug console)\n");
    else if (sd_present() && fs_mount_sd() != ESP_OK)
        say(tty, "SD card not mounted (see the debug console; kshell: mount)\n");

    kshell_run(tty);
}
