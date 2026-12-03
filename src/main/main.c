#include <stdio.h>
#include <string.h>

#include "driver/uart.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "soc/uart_pins.h"

// The computer's terminal: UART0, on the DevKit's "UART" port (USB-serial
// bridge). printf and ESP-IDF logs go to the console on the "USB" port.
#define TERMINAL_UART      UART_NUM_0
#define TERMINAL_BAUD      115200
#define TERMINAL_RX_BUFFER 256

static void terminal_init(void)
{
    const uart_config_t config = {
        .baud_rate = TERMINAL_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_param_config(TERMINAL_UART, &config));
    // Only a UART console would route UART0 to its pins for us.
    ESP_ERROR_CHECK(uart_set_pin(TERMINAL_UART, U0TXD_GPIO_NUM, U0RXD_GPIO_NUM,
                                 UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    ESP_ERROR_CHECK(uart_driver_install(TERMINAL_UART, TERMINAL_RX_BUFFER, 0, 0, NULL, 0));
}

static void terminal_write(const char *text)
{
    uart_write_bytes(TERMINAL_UART, text, strlen(text));
}

void app_main(void)
{
    terminal_init();
    printf("Terminal on UART0 at %d baud\n", TERMINAL_BAUD);

    // Clear the screen and home the cursor, hiding the boot ROM's lines.
    terminal_write("\033[2J\033[H");
    terminal_write("Hello World!\r\n");

    for (;;)
        vTaskDelay(portMAX_DELAY);
}
