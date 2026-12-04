#include <string.h>

#include "esp_err.h"
#include "kshell.h"
#include "tty.h"

void app_main(void)
{
    ESP_ERROR_CHECK(tty_init());
    tty_t *tty = tty_get(TTY_UART);

    // Clear the screen and home the cursor, hiding the boot ROM's lines.
    const char *clear = "\033[2J\033[H";
    tty_write(tty, clear, strlen(clear));

    kshell_run(tty);
}
