#include <string.h>

#include "esp_err.h"
#include "kshell.h"
#include "sd.h"
#include "tty.h"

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

    // The computer boots without the SD card; the error is shown, not fatal.
    if (sd_init() != ESP_OK)
        say(tty, "SD card bus setup failed (see the debug console)\n");

    kshell_run(tty);
}
