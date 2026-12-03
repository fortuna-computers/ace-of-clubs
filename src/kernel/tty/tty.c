#include "tty.h"

#include <stdbool.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "tty_backend.h"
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

// Raw output to the backend; the caller holds tty->lock.
static void backend_write(tty_t *tty, const char *bytes, size_t len)
{
    if (tty->backend != NULL && len > 0)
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
    return tty_uart_start(&ttys[TTY_UART]);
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
    xSemaphoreTake(tty->lock, portMAX_DELAY);
    // Terminals need "\r\n" to start a new line; programs write "\n".
    size_t start = 0;
    for (size_t i = 0; i < len; i++) {
        if (buf[i] == '\n') {
            backend_write(tty, buf + start, i - start);
            backend_write(tty, "\r\n", 2);
            start = i + 1;
        }
    }
    backend_write(tty, buf + start, len - start);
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
