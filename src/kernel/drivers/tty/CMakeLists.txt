# TTY: the kernel's abstract terminal (see doc/modules/kernel/terminal.md).
# tty_escape.c, tty_ldisc.c and tty_queue.c are plain C with no ESP-IDF
# calls, so they are also unit-tested on the host (`make test`, sources in
# test/). Kconfig adds TTY_MIRROR (copy traffic to the debug console).
idf_component_register(SRCS "tty.c" "tty_escape.c" "tty_ldisc.c" "tty_queue.c" "tty_uart.c"
                       INCLUDE_DIRS "include"
                       REQUIRES freertos esp_common
                       PRIV_REQUIRES esp_driver_uart log)
