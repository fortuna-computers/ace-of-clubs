// kshell's polled console (see kshell_con.h).
#include "kshell_con.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "driver/uart.h"
#include "driver/usb_serial_jtag.h"
#include "drivers/tty.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "hal/uart_ll.h"
#include "kshell_parse.h"
#include "sdkconfig.h"

static const char *TAG = "kshell";

#define UART_PORT     UART_NUM_0
#define ESC           0x1b
#define KEY_INTERRUPT 0x03          // Ctrl-C
#define ESCAPE_WAIT_MS 20           // for the rest of an escape sequence
#define SEQ_MAX       16            // longest escape sequence kept whole
#define SIZE_QUERY    "\033[18t"    // xterm: report the text area's size

static uart_dev_t *const uart = UART_LL_GET_HW(UART_PORT);

// The terminal's size, rows << 16 | cols.
static uint32_t size = (24u << 16) | 80u;

// Bytes of an escape sequence read ahead, handed out one per kshell_getc.
static char pending[SEQ_MAX];
static size_t pending_len, pending_pos;

// ---- Mirror: what goes out and comes in, on the debug console ----

#define MIRROR_LINE 64

static char mirror_out[MIRROR_LINE];   // output not logged yet
static size_t mirror_len;
static char mirror_in[MIRROR_LINE];    // input not logged yet
static size_t mirror_in_len;

// Log bytes as one escaped line: "con > "text"" (out) or "con < ..." (in).
static void mirror_log(char direction, const char *bytes, size_t len)
{
    char text[MIRROR_LINE * 4 + 1];
    size_t used = 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)bytes[i];
        if (c == '\n')
            used += (size_t)snprintf(text + used, sizeof text - used, "\\n");
        else if (c == '\r')
            used += (size_t)snprintf(text + used, sizeof text - used, "\\r");
        else if (c == '"' || c == '\\')
            used += (size_t)snprintf(text + used, sizeof text - used, "\\%c", c);
        else if (c >= ' ' && c < 0x7f)
            text[used++] = (char)c;
        else
            used += (size_t)snprintf(text + used, sizeof text - used, "\\x%02x", c);
        if (used >= sizeof text - 5)
            break;
    }
    text[used] = '\0';
    ESP_LOGI(TAG, "con %c \"%s\"", direction, text);
}

// Log what was gathered: input first, it came before its echo.
static void mirror_flush(void)
{
    if (mirror_in_len > 0)
        mirror_log('<', mirror_in, mirror_in_len);
    mirror_in_len = 0;
    if (mirror_len > 0)
        mirror_log('>', mirror_out, mirror_len);
    mirror_len = 0;
}

static void mirror_input(const char *bytes, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        if (mirror_in_len == sizeof mirror_in)
            mirror_flush();
        mirror_in[mirror_in_len++] = bytes[i];
    }
}

static void mirror_output(const char *bytes, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        mirror_out[mirror_len++] = bytes[i];
        if (bytes[i] == '\n' || mirror_len == sizeof mirror_out)
            mirror_flush();
    }
}

// ---- Output ----

static void uart_put(const char *bytes, size_t len)
{
    while (len > 0) {
        uint32_t room = uart_ll_get_txfifo_len(uart);
        if (room == 0)
            continue;   // spin: the FIFO drains on its own
        uint32_t n = len < room ? (uint32_t)len : room;
        uart_ll_write_txfifo(uart, (const uint8_t *)bytes, n);
        bytes += n;
        len -= n;
    }
}

void kshell_write(const char *text, size_t len)
{
    mirror_output(text, len);
    size_t start = 0;
    for (size_t i = 0; i < len; i++) {
        if (text[i] == '\n') {
            uart_put(text + start, i - start);
            uart_put("\r\n", 2);
            start = i + 1;
        }
    }
    uart_put(text + start, len - start);
}

void kshell_print(const char *fmt, ...)
{
    char buf[160];
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(buf, sizeof buf, fmt, args);
    va_end(args);
    if (n < 0)
        return;
    if ((size_t)n < sizeof buf) {
        kshell_write(buf, (size_t)n);
        return;
    }
    // Too long: show the start, and keep the newline a line ends with.
    kshell_write(buf, sizeof buf - 1);
    if (fmt[strlen(fmt) - 1] == '\n')
        kshell_write("\n", 1);
}

// ---- Input ----

// One raw byte from the UART FIFO or the debug USB port, or -1.
static int raw_byte(void)
{
    if (uart_ll_get_rxfifo_len(uart) > 0) {
        uint8_t c;
        uart_ll_read_rxfifo(uart, &c, 1);
        return c;
    }
#if CONFIG_TTY_USB_INPUT
    if (usb_serial_jtag_is_driver_installed()) {
        uint8_t c;
        if (usb_serial_jtag_read_bytes(&c, 1, 0) == 1)
            return c;
    }
#endif
    return -1;
}

// A raw byte, waiting at most ms milliseconds (forever: UINT32_MAX).
static int raw_byte_wait(uint32_t ms)
{
    int c = raw_byte();
    if (c >= 0 || ms == 0)
        return c;
    mirror_flush();   // about to wait: show what is on screen (a prompt)
    int64_t deadline = esp_timer_get_time() + (int64_t)ms * 1000;
    while ((c = raw_byte()) < 0)
        if (ms != UINT32_MAX && esp_timer_get_time() >= deadline)
            return -1;
    return c;
}

// After an ESC: read the rest of the sequence into seq (ESC included).
// Returns its length. A lone ESC (no byte follows soon) is length 1.
static size_t read_sequence(char *seq)
{
    size_t len = 0;
    seq[len++] = ESC;
    int c = raw_byte_wait(ESCAPE_WAIT_MS);
    if (c < 0)
        return len;
    seq[len++] = (char)c;
    if (c != '[' && c != 'O')
        return len;   // ESC and one byte (Alt-key)
    while (len < SEQ_MAX) {
        c = raw_byte_wait(ESCAPE_WAIT_MS);
        if (c < 0)
            break;
        seq[len++] = (char)c;
        // ESC O takes one byte; a CSI ends with a byte in 0x40..0x7E.
        if (seq[1] == 'O' || (c >= 0x40 && c <= 0x7e))
            break;
    }
    return len;
}

// The last byte handed out was a CR: a CR LF terminal's Enter is two bytes,
// and the LF may arrive later than the read that took the CR, so this
// outlives the reads (a leftover LF would be an empty line for the next one).
static bool after_cr;

static int getc_wait(uint32_t ms)
{
    if (pending_pos < pending_len)
        return (unsigned char)pending[pending_pos++];
    for (;;) {
        int c = raw_byte_wait(ms);
        if (c < 0)
            return -1;
        if (c != ESC) {
            char ch = (char)c;
            mirror_input(&ch, 1);
            bool lf_of_crlf = c == '\n' && after_cr;
            after_cr = c == '\r';
            if (lf_of_crlf)
                continue;
            return c;
        }
        after_cr = false;
        char seq[SEQ_MAX];
        size_t len = read_sequence(seq);
        mirror_input(seq, len);
        unsigned rows, cols;
        if (kshell_parse_size_report(seq, len, &rows, &cols)) {
            size = (uint32_t)rows << 16 | cols;
            continue;   // the terminal talking, not the user typing
        }
        memcpy(pending, seq, len);
        pending_len = len;
        pending_pos = 1;
        return ESC;
    }
}

int kshell_getc(void)
{
    return getc_wait(UINT32_MAX);
}

int kshell_getc_timeout(unsigned ms)
{
    return getc_wait(ms);
}

bool kshell_interrupted(void)
{
    bool interrupted = false;
    int c;
    while ((c = getc_wait(0)) >= 0)
        if (c == KEY_INTERRUPT)
            interrupted = true;
    if (interrupted)
        kshell_print("^C\n");
    return interrupted;
}

void kshell_con_size(unsigned *rows, unsigned *cols)
{
    *rows = size >> 16;
    *cols = size & 0xffff;
}

// ---- Taking and giving back the terminal ----

void kshell_con_start(void)
{
    // The UART driver's reader is frozen; its interrupt would move typed
    // bytes into the driver's buffer, out of kshell's reach.
    esp_err_t err = uart_disable_rx_intr(UART_PORT);
    if (err != ESP_OK)
        ESP_LOGE(TAG, "UART0 RX interrupt not turned off: %s", esp_err_to_name(err));
    unsigned rows, cols;
    tty_get_size(tty_get(TTY_UART), &rows, &cols);
    size = (uint32_t)rows << 16 | cols;
    pending_len = pending_pos = 0;
    kshell_write(SIZE_QUERY, strlen(SIZE_QUERY));   // the answer is read as input
}

void kshell_con_stop(void)
{
    mirror_flush();
    // Let the last bytes leave before the driver's writers come back.
    while (!uart_ll_is_tx_idle(uart))
        ;
    esp_err_t err = uart_enable_rx_intr(UART_PORT);
    if (err != ESP_OK)
        ESP_LOGE(TAG, "UART0 RX interrupt not turned back on: %s", esp_err_to_name(err));
}
