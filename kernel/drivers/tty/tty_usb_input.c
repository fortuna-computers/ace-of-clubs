// Debug input: bytes typed on the debug console (native USB-Serial-JTAG,
// the "USB" port) are fed to the TTY as if typed on the terminal. With
// the mirror on, the TTY's replies come back on the same port, so sh (and
// kshell, which reads this port's buffer itself) can be driven from the host (automated testing) without the UART.
// CONFIG_TTY_USB_INPUT turns it on.
#include "tty_backend.h"

#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_log.h"
#include "freertos/task.h"

static const char *TAG = "tty_usb";

#define RX_CHUNK       64
#define RX_TASK_STACK  4096   // 3072 left ~500 bytes free
#define RX_TASK_PRIO   5

static void rx_task(void *arg)
{
    (void)arg;
    char buf[RX_CHUNK];
    for (;;) {
        int n = usb_serial_jtag_read_bytes(buf, sizeof buf, portMAX_DELAY);
        if (n > 0)
            tty_input(buf, (size_t)n);
    }
}

esp_err_t tty_usb_input_start(void)
{
    // Reading needs the driver; the console (logs, printf) then has to go
    // through it too, or both would touch the hardware FIFO.
    usb_serial_jtag_driver_config_t config = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    esp_err_t err = usb_serial_jtag_driver_install(&config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "USB-Serial-JTAG driver install failed: %s", esp_err_to_name(err));
        return err;
    }
    usb_serial_jtag_vfs_use_driver();
    if (xTaskCreate(rx_task, "tty_usb_rx", RX_TASK_STACK, NULL, RX_TASK_PRIO, NULL) != pdPASS) {
        ESP_LOGE(TAG, "cannot create the RX task");
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "debug USB input goes to the TTY");
    return ESP_OK;
}
