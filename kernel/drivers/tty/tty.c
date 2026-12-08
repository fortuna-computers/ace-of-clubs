#include "drivers/tty.h"

#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include "tty_backend.h"
#include "tty_escape.h"
#include "tty_ldisc.h"
#include "tty_queue.h"
#include "tty_report.h"

static const char *TAG = "tty";

#define NAME_MAX_LEN 7

struct tty {
    char name[NAME_MAX_LEN + 1];    // in logs and the mirror: "tty0", "pty3"
    const tty_backend_t *backend;
    void *dev;
    unsigned mode;
    unsigned vmin, vtime;           // raw-mode read timing (tty_set_timing)
    int foreground;                 // process group Ctrl-C stops, or 0
    int interrupted;                // group to hand to the handler, or 0
    bool takes_reports;             // size reports come in with the input (the UART)
    bool hung_up;                   // the terminal went away (tty_hang_up)
    int files;                      // files open on it (tty_file_opened)
    tty_ldisc_t ldisc;
    tty_queue_t input;
    SemaphoreHandle_t lock;         // guards everything above, and output
    SemaphoreHandle_t read_lock;    // one reader at a time
    SemaphoreHandle_t write_lock;   // one waiting writer at a time (tty_write_wait)
    SemaphoreHandle_t data_ready;   // given whenever input is queued
    SemaphoreHandle_t room_ready;   // given when the backend has more room
    SemaphoreHandle_t input_room;   // given when input is read
    char mirror_out[64];            // output not yet logged by the mirror
    size_t mirror_len;
    // The terminal's size: rows << 16 | cols, one word so readers never see
    // half of an update.
    volatile uint32_t size;
};

static tty_t ttys[TTY_COUNT];
static bool initialized;

static tty_interrupt_handler_t interrupt_handler;
static void (*change_hook)(void);

static void changed(void)
{
    if (change_hook != NULL)
        change_hook();
}

void tty_changed(void)
{
    changed();
}

#define DEFAULT_ROWS 24
#define DEFAULT_COLS 80
#define CTRL_C       0x03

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
        ESP_LOGI(TAG, "%s %c \"%s\"", tty->name, direction, text);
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
        ESP_LOGW(TAG, "%s: input queue full, dropped %u bytes",
                 tty->name, (unsigned)len);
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

static void delete_semaphores(tty_t *tty)
{
    SemaphoreHandle_t all[] = { tty->lock, tty->read_lock, tty->write_lock,
                                tty->data_ready, tty->room_ready, tty->input_room };
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++)
        if (all[i] != NULL)
            vSemaphoreDelete(all[i]);
}

static esp_err_t tty_setup(tty_t *tty, const char *name)
{
    snprintf(tty->name, sizeof tty->name, "%s", name);
    tty->mode = TTY_DEFAULT_MODE;
    tty->vmin = 1;
    tty->size = (DEFAULT_ROWS << 16) | DEFAULT_COLS;
    tty->lock = xSemaphoreCreateMutex();
    tty->read_lock = xSemaphoreCreateMutex();
    tty->write_lock = xSemaphoreCreateMutex();
    tty->data_ready = xSemaphoreCreateBinary();
    tty->room_ready = xSemaphoreCreateBinary();
    tty->input_room = xSemaphoreCreateBinary();
    if (!tty->lock || !tty->read_lock || !tty->write_lock || !tty->data_ready
        || !tty->room_ready || !tty->input_room) {
        ESP_LOGE(TAG, "%s: out of memory for semaphores", name);
        delete_semaphores(tty);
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
        char name[NAME_MAX_LEN + 1];
        snprintf(name, sizeof name, "tty%d", i);
        esp_err_t err = tty_setup(&ttys[i], name);
        if (err != ESP_OK)
            return err;
    }
    ttys[TTY_UART].takes_reports = true;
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

esp_err_t tty_create(const char *name, const tty_backend_t *backend, void *dev,
                     tty_t **out)
{
    // In PSRAM: the input queue and line make it ~1.5 KB, and a TTY is not
    // speed-critical.
    tty_t *tty = heap_caps_calloc(1, sizeof *tty, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (tty == NULL) {
        ESP_LOGE(TAG, "%s: out of memory", name);
        return ESP_ERR_NO_MEM;
    }
    esp_err_t err = tty_setup(tty, name);
    if (err != ESP_OK) {
        heap_caps_free(tty);
        return err;
    }
    tty->backend = backend;
    tty->dev = dev;
    *out = tty;
    return ESP_OK;
}

void tty_destroy(tty_t *tty)
{
    xSemaphoreTake(tty->lock, portMAX_DELAY);
    mirror_flush(tty);
    xSemaphoreGive(tty->lock);
    delete_semaphores(tty);
    heap_caps_free(tty);
}

// A size report at bytes[0] is the terminal talking, not the user typing:
// keep the size and return the report's length so it is skipped. Only a
// TTY that takes reports (the UART's) looks for them.
static size_t take_size_report(tty_t *tty, const char *bytes, size_t len)
{
    if (!tty->takes_reports)
        return 0;
    unsigned rows = 0, cols = 0;
    size_t n = tty_report_size(bytes, len, &rows, &cols);
    if (n > 0 && rows > 0) {
        tty->size = ((uint32_t)rows << 16) | cols;
        ESP_LOGI(TAG, "%s: terminal size %ux%u (rows x columns)", tty->name, rows, cols);
    } else if (n > 0) {
        ESP_LOGW(TAG, "%s: size report with no usable size, ignored", tty->name);
    }
    return n;
}

// Feed typed bytes to the line discipline. The caller holds tty->lock,
// which is let go while the interrupt handler runs.
static void input_locked(tty_t *tty, const char *bytes, size_t len)
{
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
            ESP_LOGI(TAG, "%s: Ctrl-C, interrupting group %d", tty->name, pgid);
            if (interrupt_handler != NULL)
                interrupt_handler(pgid, SIGINT);
            xSemaphoreTake(tty->lock, portMAX_DELAY);
        }
    }
}

void tty_input_to(tty_t *tty, const char *bytes, size_t len)
{
    xSemaphoreTake(tty->lock, portMAX_DELAY);
    input_locked(tty, bytes, len);
    xSemaphoreGive(tty->lock);
}

void tty_input(const char *bytes, size_t len)
{
    tty_input_to(&ttys[TTY_UART], bytes, len);
}

// How many typed bytes the input queue surely has room for; the caller
// holds tty->lock. A byte becomes at most one queue slot, except that in
// canonical mode Enter or Ctrl-D delivers the line being edited, typed
// earlier, all at once: keep room for a whole line. When this is 0 the
// queue holds input, so a reader can make progress and make room.
static size_t input_room_locked(const tty_t *tty)
{
    size_t free = TTY_QUEUE_SIZE - tty_queue_count(&tty->input);
    size_t reserve = (tty->mode & TTY_CANONICAL) ? TTY_LINE_MAX + 1 : 0;
    return free > reserve ? free - reserve : 0;
}

ssize_t tty_input_wait(tty_t *tty, const char *bytes, size_t len, TickType_t timeout)
{
    if (len == 0)
        return 0;
    TimeOut_t start;
    vTaskSetTimeOutState(&start);
    for (;;) {
        xSemaphoreTake(tty->lock, portMAX_DELAY);
        size_t n = input_room_locked(tty);
        // Ctrl-C must get through to a busy program that reads nothing.
        if (n == 0 && bytes[0] == CTRL_C && tty->ldisc.interrupt)
            n = 1;
        if (n > len)
            n = len;
        if (n > 0)
            input_locked(tty, bytes, n);
        xSemaphoreGive(tty->lock);
        if (n > 0)
            return (ssize_t)n;
        if (xTaskCheckForTimeOut(&start, &timeout) == pdTRUE)
            return TTY_TIMEOUT;
        xSemaphoreTake(tty->input_room, timeout);
    }
}

bool tty_input_ready(tty_t *tty)
{
    xSemaphoreTake(tty->lock, portMAX_DELAY);
    bool ready = input_room_locked(tty) > 0;
    xSemaphoreGive(tty->lock);
    return ready;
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
        bool hung_up = tty->hung_up;
        if (n == 0 && !end_of_file && !hung_up)
            mirror_flush(tty);   // the reader waits: show what is on screen (a prompt)
        xSemaphoreGive(tty->lock);
        if (n > 0 || end_of_file) {
            // Room in the queue: a pty's master side may write again.
            xSemaphoreGive(tty->input_room);
            changed();
            result = (ssize_t)n;
            break;
        }
        if (hung_up) {
            result = 0;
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
    bool readable = tty_queue_count(&tty->input) > 0 || tty->hung_up;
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

// Write as much of buf as the backend has room for, '\n' as "\r\n"; the
// caller holds tty->lock. Returns the bytes of buf that went.
static size_t write_fitting(tty_t *tty, const char *buf, size_t len)
{
    size_t room = tty->backend->room(tty->dev);
    char chunk[WRITE_CHUNK];
    size_t used = 0, taken = 0;
    while (taken < len) {
        size_t need = buf[taken] == '\n' ? 2 : 1;
        if (used + need > room)
            break;
        if (used + need > sizeof chunk) {
            backend_write(tty, chunk, used);
            room -= used;
            used = 0;
            continue;
        }
        if (buf[taken] == '\n')
            chunk[used++] = '\r';
        chunk[used++] = buf[taken++];
    }
    backend_write(tty, chunk, used);
    return taken;
}

ssize_t tty_write_wait(tty_t *tty, const char *buf, size_t len, TickType_t timeout)
{
    if (len == 0)
        return 0;
    if (tty->backend == NULL || tty->backend->room == NULL)
        return (ssize_t)tty_write(tty, buf, len);   // the UART: never short of room

    TimeOut_t start;
    vTaskSetTimeOutState(&start);
    if (xSemaphoreTake(tty->write_lock, timeout) != pdTRUE)
        return TTY_TIMEOUT;
    xTaskCheckForTimeOut(&start, &timeout);   // time spent waiting for the lock

    size_t done = 0;
    ssize_t result;
    for (;;) {
        xSemaphoreTake(tty->lock, portMAX_DELAY);
        bool hung_up = tty->hung_up;
        if (!hung_up)
            done += write_fitting(tty, buf + done, len - done);
        xSemaphoreGive(tty->lock);
        if (hung_up) {
            result = done > 0 ? (ssize_t)done : TTY_HUNG_UP;
            break;
        }
        if (done == len) {
            result = (ssize_t)done;
            break;
        }
        if (xTaskCheckForTimeOut(&start, &timeout) == pdTRUE) {
            result = done > 0 ? (ssize_t)done : TTY_TIMEOUT;
            break;
        }
        xSemaphoreTake(tty->room_ready, timeout);
    }
    xSemaphoreGive(tty->write_lock);
    return result;
}

bool tty_writable(tty_t *tty)
{
    xSemaphoreTake(tty->lock, portMAX_DELAY);
    bool writable = !tty->hung_up
        && (tty->backend == NULL || tty->backend->room == NULL
            || tty->backend->room(tty->dev) > 0);
    xSemaphoreGive(tty->lock);
    return writable;
}

bool tty_hung_up(tty_t *tty)
{
    xSemaphoreTake(tty->lock, portMAX_DELAY);
    bool hung_up = tty->hung_up;
    xSemaphoreGive(tty->lock);
    return hung_up;
}

void tty_hang_up(tty_t *tty)
{
    xSemaphoreTake(tty->lock, portMAX_DELAY);
    tty->hung_up = true;
    int pgid = tty->foreground;
    mirror_flush(tty);
    xSemaphoreGive(tty->lock);
    // Wake whoever waits, so they see it.
    xSemaphoreGive(tty->data_ready);
    xSemaphoreGive(tty->room_ready);
    xSemaphoreGive(tty->input_room);
    changed();
    ESP_LOGI(TAG, "%s: hung up", tty->name);
    if (pgid != 0) {
        ESP_LOGI(TAG, "%s: hang-up, ending group %d", tty->name, pgid);
        if (interrupt_handler != NULL)
            interrupt_handler(pgid, SIGHUP);
    }
}

void tty_room_changed(tty_t *tty)
{
    xSemaphoreGive(tty->room_ready);
    changed();
}

void tty_file_opened(tty_t *tty)
{
    xSemaphoreTake(tty->lock, portMAX_DELAY);
    tty->files++;
    xSemaphoreGive(tty->lock);
}

void tty_file_closed(tty_t *tty)
{
    xSemaphoreTake(tty->lock, portMAX_DELAY);
    bool last = --tty->files == 0;
    void (*closed)(void *) = tty->backend != NULL ? tty->backend->closed : NULL;
    void *dev = tty->dev;
    xSemaphoreGive(tty->lock);
    // Last: the backend may destroy the TTY, so nothing touches it after.
    if (last && closed != NULL)
        closed(dev);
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
        ESP_LOGE(TAG, "%s: unknown mode flags 0x%x", tty->name, mode);
        return ESP_ERR_INVALID_ARG;
    }
    xSemaphoreTake(tty->lock, portMAX_DELAY);
    tty->mode = mode;
    tty_ldisc_set_mode(&tty->ldisc, mode & TTY_CANONICAL, mode & TTY_ECHO);
    tty_ldisc_set_crnl(&tty->ldisc, mode & TTY_CRNL);
    update_interrupt(tty);
    xSemaphoreGive(tty->lock);
    xSemaphoreGive(tty->input_room);   // the room a master writer may use changed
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
    uint32_t size = tty->size;
    *rows = size >> 16;
    *cols = size & 0xffff;
}

esp_err_t tty_set_size(tty_t *tty, unsigned rows, unsigned cols)
{
    if (tty->takes_reports) {
        ESP_LOGW(TAG, "%s: size comes from the terminal's reports, not set", tty->name);
        return ESP_ERR_NOT_SUPPORTED;
    }
    if (rows < 1 || rows > TTY_SIZE_MAX || cols < 1 || cols > TTY_SIZE_MAX) {
        ESP_LOGW(TAG, "%s: bad size %ux%u", tty->name, rows, cols);
        return ESP_ERR_INVALID_ARG;
    }
    tty->size = ((uint32_t)rows << 16) | cols;
    return ESP_OK;
}

int tty_get_foreground(tty_t *tty)
{
    xSemaphoreTake(tty->lock, portMAX_DELAY);
    int pgid = tty->foreground;
    xSemaphoreGive(tty->lock);
    return pgid;
}
