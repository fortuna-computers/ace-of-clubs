#include "drivers/tty.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include "tty_backend.h"
#include "tty_escape.h"
#include "tty_ldisc.h"
#include "tty_queue.h"
#include "tty_report.h"

static const char *TAG = "tty";

struct tty {
    int number;
    const tty_backend_t *backend;
    void *dev;
    unsigned mode;
    unsigned vmin, vtime;           // raw-mode read timing (tty_set_timing)
    int foreground;                 // process group Ctrl-C stops, or 0
    int interrupted;                // group to hand to the handler, or 0
    tty_ldisc_t ldisc;
    tty_queue_t input;
    SemaphoreHandle_t lock;         // guards everything above, and output
    SemaphoreHandle_t read_lock;    // one reader at a time
    SemaphoreHandle_t data_ready;   // given whenever input is queued
    char mirror_out[64];            // output not yet logged by the mirror
    size_t mirror_len;
};

static tty_t ttys[TTY_COUNT];
static bool initialized;

// The TTY the terminal shows. It changes under the lock of the TTY that was
// shown, so a write in progress finishes before the switch. shown_bits has
// the shown TTY's bit set (1 << number), for writers waiting their turn.
static tty_t *shown;
static EventGroupHandle_t shown_bits;
static SemaphoreHandle_t show_lock;   // one tty_show at a time
static tty_interrupt_handler_t interrupt_handler;
static void (*change_hook)(void);

static void changed(void)
{
    if (change_hook != NULL)
        change_hook();
}

// The terminal's size, from its last size report (tty_report.h). All TTYs
// share the one terminal on the UART, so they share its size. One word
// (rows << 16 | cols), so readers never see half of an update.
#define DEFAULT_ROWS 24
#define DEFAULT_COLS 80
static volatile uint32_t terminal_size = (DEFAULT_ROWS << 16) | DEFAULT_COLS;

#define MIRROR_CHUNK 64   // input bytes per log line
#define WRITE_CHUNK  128  // output bytes per backend write

// Copy terminal traffic to the debug console as escaped text: '<' came
// from the terminal, '>' went to it. Input is logged as it arrives, one
// line per chunk. Output is gathered and logged one terminal line at a time,
// so echoed keys show as one log line; what is left of a line (a prompt) is
// logged when input arrives or a reader waits for it.
#if CONFIG_TTY_MIRROR
static void mirror_log(const tty_t *tty, char direction, const char *bytes, size_t len)
{
    char text[MIRROR_CHUNK * TTY_ESCAPE_MAX + 1];
    while (len > 0) {
        size_t used = tty_escape(text, sizeof text, bytes, len);
        ESP_LOGI(TAG, "tty%d %c \"%s\"", tty->number, direction, text);
        bytes += used;
        len -= used;
    }
}
#endif

// Log the gathered output; the caller holds tty->lock.
static void mirror_flush(tty_t *tty)
{
#if CONFIG_TTY_MIRROR
    mirror_log(tty, '>', tty->mirror_out, tty->mirror_len);
    tty->mirror_len = 0;
#else
    (void)tty;
#endif
}

static void mirror_output(tty_t *tty, const char *bytes, size_t len)
{
#if CONFIG_TTY_MIRROR
    for (size_t i = 0; i < len; i++) {
        tty->mirror_out[tty->mirror_len++] = bytes[i];
        if (bytes[i] == '\n' || tty->mirror_len == sizeof tty->mirror_out)
            mirror_flush(tty);
    }
#else
    (void)tty; (void)bytes; (void)len;
#endif
}

static void mirror_input(tty_t *tty, const char *bytes, size_t len)
{
#if CONFIG_TTY_MIRROR
    mirror_flush(tty);   // keep the log in the order things happened
    mirror_log(tty, '<', bytes, len);
#else
    (void)tty; (void)bytes; (void)len;
#endif
}

// Raw output to the backend; the caller holds tty->lock.
static void backend_write(tty_t *tty, const char *bytes, size_t len)
{
    if (tty->backend == NULL || len == 0)
        return;
    mirror_output(tty, bytes, len);
    tty->backend->write(tty->dev, bytes, len);
}

static void ldisc_echo(void *ctx, const char *text, size_t len)
{
    backend_write(ctx, text, len);
}

static bool ldisc_deliver(void *ctx, const char *bytes, size_t len, bool end_of_file)
{
    tty_t *tty = ctx;
    if (!tty_queue_put(&tty->input, bytes, len, end_of_file)) {
        ESP_LOGW(TAG, "tty%d: input queue full, dropped %u bytes",
                 tty->number, (unsigned)len);
        return false;
    }
    xSemaphoreGive(tty->data_ready);
    changed();
    return true;
}

// Ctrl-C: unread input goes too, and tty_input calls the handler once it
// lets go of the lock. The caller holds tty->lock.
static void ldisc_interrupt(void *ctx)
{
    tty_t *tty = ctx;
    tty_queue_init(&tty->input);
    tty->interrupted = tty->foreground;
}

static esp_err_t tty_setup(tty_t *tty, int number)
{
    tty->number = number;
    tty->mode = TTY_DEFAULT_MODE;
    tty->vmin = 1;
    tty->lock = xSemaphoreCreateMutex();
    tty->read_lock = xSemaphoreCreateMutex();
    tty->data_ready = xSemaphoreCreateBinary();
    if (!tty->lock || !tty->read_lock || !tty->data_ready) {
        ESP_LOGE(TAG, "tty%d: out of memory for semaphores", number);
        return ESP_ERR_NO_MEM;
    }
    const tty_ldisc_ops_t ops = { ldisc_echo, ldisc_deliver, ldisc_interrupt, tty };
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
    shown_bits = xEventGroupCreate();
    show_lock = xSemaphoreCreateMutex();
    if (!shown_bits || !show_lock) {
        ESP_LOGE(TAG, "out of memory for the shown-TTY state");
        return ESP_ERR_NO_MEM;
    }
    shown = &ttys[TTY_UART];
    xEventGroupSetBits(shown_bits, 1u << TTY_UART);
    initialized = true;
    esp_err_t err = tty_uart_start();
    // Terminals that know the question answer with a size report;
    // the graphics card also sends one on its own when it starts.
    if (err == ESP_OK)
        tty_write(&ttys[TTY_UART], TTY_SIZE_QUERY, strlen(TTY_SIZE_QUERY));
#if CONFIG_TTY_USB_INPUT
    // A debug aid: the UART terminal keeps working without it.
    if (err == ESP_OK)
        tty_usb_input_start();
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

void tty_attach(const tty_backend_t *backend, void *dev)
{
    for (int i = 0; i < TTY_COUNT; i++) {
        tty_t *tty = &ttys[i];
        xSemaphoreTake(tty->lock, portMAX_DELAY);
        tty->backend = backend;
        tty->dev = dev;
        xSemaphoreGive(tty->lock);
    }
    ESP_LOGI(TAG, "tty0..tty%d on %s", TTY_COUNT - 1, backend->name);
}

// Lock the shown TTY and return it. Rechecked under its lock: a switch
// may have happened while waiting for it.
static tty_t *lock_shown(void)
{
    for (;;) {
        tty_t *tty = shown;
        xSemaphoreTake(tty->lock, portMAX_DELAY);
        if (tty == shown)
            return tty;
        xSemaphoreGive(tty->lock);
    }
}

// A size report at bytes[0] is the terminal talking, not the user typing:
// keep the size and return the report's length so it is skipped.
static size_t take_size_report(const tty_t *tty, const char *bytes, size_t len)
{
    unsigned rows = 0, cols = 0;
    size_t n = tty_report_size(bytes, len, &rows, &cols);
    if (n > 0 && rows > 0) {
        terminal_size = ((uint32_t)rows << 16) | cols;
        ESP_LOGI(TAG, "tty%d: terminal size %ux%u (rows x columns)", tty->number, rows, cols);
    } else if (n > 0) {
        ESP_LOGW(TAG, "tty%d: size report with no usable size, ignored", tty->number);
    }
    return n;
}

void tty_input(const char *bytes, size_t len)
{
    tty_t *tty = lock_shown();
    mirror_input(tty, bytes, len);
    for (size_t i = 0; i < len; i++) {
        size_t report = take_size_report(tty, bytes + i, len - i);
        if (report > 0) {
            i += report - 1;
            continue;
        }
        tty_ldisc_input(&tty->ldisc, bytes[i]);
        int pgid = tty->interrupted;
        if (pgid != 0) {
            // The processes are stopped before the bytes after Ctrl-C are
            // handled, so they go to whoever has the terminal next. Outside
            // the lock: stopping them may wait for them to write.
            tty->interrupted = 0;
            xSemaphoreGive(tty->lock);
            ESP_LOGI(TAG, "tty%d: Ctrl-C, interrupting group %d", tty->number, pgid);
            if (interrupt_handler != NULL)
                interrupt_handler(pgid);
            xSemaphoreTake(tty->lock, portMAX_DELAY);
        }
    }
    xSemaphoreGive(tty->lock);
}

ssize_t tty_read(tty_t *tty, char *buf, size_t len, TickType_t timeout)
{
    if (len == 0)
        return 0;

    TimeOut_t start;
    vTaskSetTimeOutState(&start);
    if (xSemaphoreTake(tty->read_lock, timeout) != pdTRUE)
        return TTY_TIMEOUT;
    xTaskCheckForTimeOut(&start, &timeout);   // time spent waiting for the lock

    ssize_t result;
    for (;;) {
        xSemaphoreTake(tty->lock, portMAX_DELAY);
        bool canonical = tty->mode & TTY_CANONICAL;
        bool end_of_file;
        size_t n = tty_queue_get(&tty->input, buf, len, canonical, &end_of_file);
        if (n == 0 && !end_of_file)
            mirror_flush(tty);   // the reader waits: show what is on screen (a prompt)
        xSemaphoreGive(tty->lock);
        if (n > 0 || end_of_file) {
            result = (ssize_t)n;
            break;
        }
        if (xTaskCheckForTimeOut(&start, &timeout) == pdTRUE) {
            result = TTY_TIMEOUT;
            break;
        }
        xSemaphoreTake(tty->data_ready, timeout);
    }
    xSemaphoreGive(tty->read_lock);
    return result;
}

bool tty_readable(tty_t *tty)
{
    xSemaphoreTake(tty->lock, portMAX_DELAY);
    bool readable = tty_queue_count(&tty->input) > 0;
    if (!readable)
        mirror_flush(tty);
    xSemaphoreGive(tty->lock);
    return readable;
}

size_t tty_write(tty_t *tty, const char *buf, size_t len)
{
    // Terminals need "\r\n" to start a new line; programs write "\n".
    // The translated text is gathered in chunks, so the backend sees a few
    // large writes instead of many small ones.
    char chunk[WRITE_CHUNK];
    size_t used = 0;
    for (;;) {
        xSemaphoreTake(tty->lock, portMAX_DELAY);
        if (tty == shown)
            break;
        xSemaphoreGive(tty->lock);
        tty_wait_shown(tty, portMAX_DELAY);
    }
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

void tty_show(tty_t *tty)
{
    xSemaphoreTake(show_lock, portMAX_DELAY);
    tty_t *old = shown;
    if (old != tty) {
        xSemaphoreTake(old->lock, portMAX_DELAY);
        mirror_flush(old);
        shown = tty;
        xEventGroupClearBits(shown_bits, 1u << old->number);
        xEventGroupSetBits(shown_bits, 1u << tty->number);
        xSemaphoreGive(old->lock);
        ESP_LOGI(TAG, "tty%d shown (was tty%d)", tty->number, old->number);
    }
    xSemaphoreGive(show_lock);
    if (old != tty)
        changed();
}

bool tty_is_shown(tty_t *tty)
{
    return shown == tty;
}

bool tty_wait_shown(tty_t *tty, TickType_t timeout)
{
    EventBits_t bit = 1u << tty->number;
    return (xEventGroupWaitBits(shown_bits, bit, pdFALSE, pdTRUE, timeout) & bit) != 0;
}

// Ctrl-C interrupts only with a foreground group and TTY_SIGNALS on; the
// caller holds tty->lock.
static void update_interrupt(tty_t *tty)
{
    tty_ldisc_set_interrupt(&tty->ldisc,
                            tty->foreground != 0 && (tty->mode & TTY_SIGNALS));
}

esp_err_t tty_set_mode(tty_t *tty, unsigned mode)
{
    if (mode & ~(TTY_CANONICAL | TTY_ECHO | TTY_SIGNALS | TTY_CRNL)) {
        ESP_LOGE(TAG, "tty%d: unknown mode flags 0x%x", tty->number, mode);
        return ESP_ERR_INVALID_ARG;
    }
    xSemaphoreTake(tty->lock, portMAX_DELAY);
    tty->mode = mode;
    tty_ldisc_set_mode(&tty->ldisc, mode & TTY_CANONICAL, mode & TTY_ECHO);
    tty_ldisc_set_crnl(&tty->ldisc, mode & TTY_CRNL);
    update_interrupt(tty);
    xSemaphoreGive(tty->lock);
    return ESP_OK;
}

unsigned tty_get_mode(const tty_t *tty)
{
    return tty->mode;
}

void tty_set_timing(tty_t *tty, unsigned vmin, unsigned vtime)
{
    xSemaphoreTake(tty->lock, portMAX_DELAY);
    tty->vmin = vmin;
    tty->vtime = vtime;
    xSemaphoreGive(tty->lock);
}

void tty_get_timing(const tty_t *tty, unsigned *vmin, unsigned *vtime)
{
    *vmin = tty->vmin;
    *vtime = tty->vtime;
}

void tty_set_interrupt_handler(tty_interrupt_handler_t handler)
{
    interrupt_handler = handler;
}

void tty_set_change_hook(void (*hook)(void))
{
    change_hook = hook;
}

void tty_set_foreground(tty_t *tty, int pgid)
{
    xSemaphoreTake(tty->lock, portMAX_DELAY);
    tty->foreground = pgid;
    update_interrupt(tty);
    xSemaphoreGive(tty->lock);
}

void tty_get_size(const tty_t *tty, unsigned *rows, unsigned *cols)
{
    (void)tty;   // one terminal for now: every TTY has its size
    uint32_t size = terminal_size;
    *rows = size >> 16;
    *cols = size & 0xffff;
}

int tty_get_foreground(tty_t *tty)
{
    xSemaphoreTake(tty->lock, portMAX_DELAY);
    int pgid = tty->foreground;
    xSemaphoreGive(tty->lock);
    return pgid;
}
