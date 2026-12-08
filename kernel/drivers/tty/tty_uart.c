// UART backend: the serial terminal on UART0, the DevKit's "UART" port
// (USB-serial bridge). A task waits for received bytes and feeds the TTY.
#include "driver/uart.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "soc/uart_pins.h"
#include "tty_backend.h"
#include "tty_report.h"

#define UART_PORT       UART_NUM_0
#define UART_BAUD       115200
#define UART_RX_BUFFER  256
#define RX_CHUNK        64
#define RX_TASK_STACK   3072
#define RX_TASK_PRIO    5   // above app tasks (1), so typing feels instant
#define ESCAPE_WAIT     pdMS_TO_TICKS(20)   // for the rest of an escape sequence

static const char *TAG = "tty_uart";

static void uart_write(void *dev, const char *bytes, size_t len)
{
    (void)dev;
    uart_write_bytes(UART_PORT, bytes, len);
}

static const tty_backend_t uart_backend = { .name = "UART0", .write = uart_write };

static void rx_task(void *arg)
{
    (void)arg;
    char buf[RX_CHUNK];
    for (;;) {
        // Block for the first byte, then take whatever else has arrived,
        // so a paste is handled in one go.
        int n = uart_read_bytes(UART_PORT, buf, 1, portMAX_DELAY);
        if (n < 0) {
            ESP_LOGE(TAG, "uart_read_bytes failed");
            continue;
        }
        size_t waiting = 0;
        uart_get_buffered_data_len(UART_PORT, &waiting);
        if (n == 1 && waiting > 0) {
            size_t more = waiting < RX_CHUNK - 1 ? waiting : RX_CHUNK - 1;
            int m = uart_read_bytes(UART_PORT, buf + 1, more, 0);
            if (m > 0)
                n += m;
        }
        // An escape sequence (a key, a size report) is a few bytes sent at
        // once; a chunk cut in the middle of one waits briefly for the rest,
        // so the TTY sees it whole. A bare Esc key costs this wait.
        while (n < RX_CHUNK && tty_report_incomplete(buf, (size_t)n)) {
            int m = uart_read_bytes(UART_PORT, buf + n, 1, ESCAPE_WAIT);
            if (m <= 0)
                break;
            n += m;
        }
        tty_input(buf, n);
    }
}

esp_err_t tty_uart_start(void)
{
    const uart_config_t config = {
        .baud_rate = UART_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    esp_err_t err = uart_param_config(UART_PORT, &config);
    // Only a UART console would route UART0 to its pins for us.
    if (err == ESP_OK)
        err = uart_set_pin(UART_PORT, U0TXD_GPIO_NUM, U0RXD_GPIO_NUM,
                           UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    if (err == ESP_OK)
        err = uart_driver_install(UART_PORT, UART_RX_BUFFER, 0, 0, NULL, 0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "UART0 setup failed: %s", esp_err_to_name(err));
        return err;
    }

    tty_attach(&uart_backend, NULL);
    if (xTaskCreate(rx_task, "tty_uart_rx", RX_TASK_STACK, NULL,
                    RX_TASK_PRIO, NULL) != pdPASS) {
        ESP_LOGE(TAG, "cannot create the RX task");
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "UART0 at %d baud, 8N1", UART_BAUD);
    return ESP_OK;
}
