#include <stdio.h>
#include <string.h>

#include "esp_err.h"
#include "tty.h"

static void say(tty_t *tty, const char *text)
{
    tty_write(tty, text, strlen(text));
}

// Until kshell exists: echo each line typed on the serial terminal.
void app_main(void)
{
    ESP_ERROR_CHECK(tty_init());
    tty_t *tty = tty_get(TTY_UART);

    // Clear the screen and home the cursor, hiding the boot ROM's lines.
    say(tty, "\033[2J\033[H");
    say(tty, "Fortuna 7\n");

    char line[128];
    for (;;) {
        say(tty, "> ");
        size_t n = tty_read(tty, line, sizeof line, portMAX_DELAY);
        say(tty, "you typed: ");
        tty_write(tty, line, n);
    }
}
