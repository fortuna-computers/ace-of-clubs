#include "drivers/tty.h"

#include <stdbool.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include "tty_backend.h"
#include "tty_escape.h"
#include "tty_ldisc.h"
#include "tty_queue.h"

static const char *TAG = "tty";

struct tty {
    int number;
    const tty_backend_t *backend;
    void *dev;
    unsigned mode;
    tty_ldisc_t ldisc;
    tty_queue_t input;
    SemaphoreHandle_t lock;         // guards everything above, and output
    SemaphoreHandle_t read_lock;    // one reader at a time
    SemaphoreHandle_t data_ready;   // given whenever input is queued
};

static tty_t ttys[TTY_COUNT];
static bool initialized;

#define MIRROR_CHUNK 64   // input bytes per log line
#define WRITE_CHUNK  128  // output bytes per backend write (and log line)

// Copy terminal traffic to the debug console as escaped text, one log line
// per chunk: '<' came from the terminal, '>' went to it.
static void mirror(const tty_t *tty, char direction, const char *bytes, size_t len)
{
#if CONFIG_TTY_MIRROR
    char text[MIRROR_CHUNK * TTY_ESCAPE_MAX + 1];
    while (len > 0) {
        size_t used = tty_escape(text, sizeof text, bytes, len);
        ESP_LOGI(TAG, "tty%d %c \"%s\"", tty->number, direction, text);
        bytes += used;
        len -= used;
    }
#else
    (void)tty; (void)direction; (void)bytes; (void)len;
#endif
}

// Raw output to the backend; the caller holds tty->lock.
static void backend_write(tty_t *tty, const char *bytes, size_t len)
{
    if (tty->backend == NULL || len == 0)
        return;
    mirror(tty, '>', bytes, len);
    tty->backend->write(tty->dev, bytes, len);
}

static void ldisc_echo(void *ctx, const char *text, size_t len)
{
    backend_write(ctx, text, len);
}

static bool ldisc_deliver(void *ctx, const char *bytes, size_t len)
{
    tty_t *tty = ctx;
    if (!tty_queue_put(&tty->input, bytes, len)) {
        ESP_LOGW(TAG, "tty%d: input queue full, dropped %u bytes",
                 tty->number, (unsigned)len);
        return false;
    }
    xSemaphoreGive(tty->data_ready);
    return true;
}

static esp_err_t tty_setup(tty_t *tty, int number)
{
    tty->number = number;
    tty->mode = TTY_DEFAULT_MODE;
    tty->lock = xSemaphoreCreateMutex();
    tty->read_lock = xSemaphoreCreateMutex();
    tty->data_ready = xSemaphoreCreateBinary();
    if (!tty->lock || !tty->read_lock || !tty->data_ready) {
        ESP_LOGE(TAG, "tty%d: out of memory for semaphores", number);
        return ESP_ERR_NO_MEM;
    }
    const tty_ldisc_ops_t ops = { ldisc_echo, ldisc_deliver, tty };
    tty_ldisc_init(&tty->ldisc, &ops);
    tty_queue_init(&tty->input);
    return ESP_OK;
}

esp_err_t tty_init(void)
{
    if (initialized) {
        ESP_LOGE(TAG, "tty_init called twice");
        return ESP_ERR_INVALID_STATE;
    }
    for (int i = 0; i < TTY_COUNT; i++) {
        esp_err_t err = tty_setup(&ttys[i], i);
        if (err != ESP_OK)
            return err;
    }
    initialized = true;
    esp_err_t err = tty_uart_start(&ttys[TTY_UART]);
#if CONFIG_TTY_USB_INPUT
    // A debug aid: the UART terminal keeps working without it.
    if (err == ESP_OK)
        tty_usb_input_start(&ttys[TTY_UART]);
#endif
    return err;
}

tty_t *tty_get(int number)
{
    if (!initialized) {
        ESP_LOGE(TAG, "tty_get(%d) before tty_init", number);
        return NULL;
    }
    if (number < 0 || number >= TTY_COUNT) {
        ESP_LOGE(TAG, "tty_get(%d): no such TTY (have %d)", number, TTY_COUNT);
        return NULL;
    }
    return &ttys[number];
}

void tty_attach(tty_t *tty, const tty_backend_t *backend, void *dev)
{
    xSemaphoreTake(tty->lock, portMAX_DELAY);
    tty->backend = backend;
    tty->dev = dev;
    xSemaphoreGive(tty->lock);
    ESP_LOGI(TAG, "tty%d on %s", tty->number, backend->name);
}

void tty_input(tty_t *tty, const char *bytes, size_t len)
{
    xSemaphoreTake(tty->lock, portMAX_DELAY);
    mirror(tty, '<', bytes, len);
    for (size_t i = 0; i < len; i++)
        tty_ldisc_input(&tty->ldisc, bytes[i]);
    xSemaphoreGive(tty->lock);
}

size_t tty_read(tty_t *tty, char *buf, size_t len, TickType_t timeout)
{
    if (len == 0)
        return 0;

    TimeOut_t start;
    vTaskSetTimeOutState(&start);
    if (xSemaphoreTake(tty->read_lock, timeout) != pdTRUE)
        return 0;
    xTaskCheckForTimeOut(&start, &timeout);   // time spent waiting for the lock

    size_t n;
    for (;;) {
        xSemaphoreTake(tty->lock, portMAX_DELAY);
        bool canonical = tty->mode & TTY_CANONICAL;
        n = tty_queue_get(&tty->input, buf, len, canonical);
        xSemaphoreGive(tty->lock);
        if (n > 0 || xTaskCheckForTimeOut(&start, &timeout) == pdTRUE)
            break;
        xSemaphoreTake(tty->data_ready, timeout);
    }
    xSemaphoreGive(tty->read_lock);
    return n;
}

size_t tty_write(tty_t *tty, const char *buf, size_t len)
{
    // Terminals need "\r\n" to start a new line; programs write "\n".
    // The translated text is gathered in chunks, so the backend (and the
    // mirror) sees a few large writes instead of many small ones.
    char chunk[WRITE_CHUNK];
    size_t used = 0;
    xSemaphoreTake(tty->lock, portMAX_DELAY);
    for (size_t i = 0; i < len; i++) {
        if (used + 2 > sizeof chunk) {
            backend_write(tty, chunk, used);
            used = 0;
        }
        if (buf[i] == '\n')
            chunk[used++] = '\r';
        chunk[used++] = buf[i];
    }
    backend_write(tty, chunk, used);
    xSemaphoreGive(tty->lock);
    return len;
}

esp_err_t tty_set_mode(tty_t *tty, unsigned mode)
{
    if (mode & ~(TTY_CANONICAL | TTY_ECHO)) {
        ESP_LOGE(TAG, "tty%d: unknown mode flags 0x%x", tty->number, mode);
        return ESP_ERR_INVALID_ARG;
    }
    xSemaphoreTake(tty->lock, portMAX_DELAY);
    tty->mode = mode;
    tty_ldisc_set_mode(&tty->ldisc, mode & TTY_CANONICAL, mode & TTY_ECHO);
    xSemaphoreGive(tty->lock);
    return ESP_OK;
}

unsigned tty_get_mode(const tty_t *tty)
{
    return tty->mode;
}
