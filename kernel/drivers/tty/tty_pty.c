// Pseudo-terminals (drivers/pty.h): a table of PTY_MAX slots, each a TTY
// (tty_create) on the pty backend and a ring for its output.
//
// Locks: the TTY's lock is taken before a slot's (the backend's write and
// room run under the TTY's lock and take the slot's); never the other
// way. A slot is freed when its holds reach 0: one for the master side,
// one for the slave side (all of its files), and the master's is let go
// only after the hang-up, so the TTY outlives its interrupt handler.
#include "drivers/pty.h"

#include <errno.h>
#include <poll.h>
#include <stdbool.h>
#include <stdio.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "pty_ring.h"
#include "tty_backend.h"

static const char *TAG = "pty";

struct pty {
    int number;                   // the slot: pty0..pty7 in logs
    bool used;                    // guarded by slots_lock
    tty_t *tty;
    pty_ring_t out;               // slave output not read by the master
    bool slave_open;              // some file is open on the TTY
    int holds;                    // master side + slave side; 0: free the slot
    SemaphoreHandle_t lock;       // guards out, slave_open and holds
    SemaphoreHandle_t readable;   // given when output arrives or the slave side goes
};

static pty_t slots[PTY_MAX];
static portMUX_TYPE slots_lock = portMUX_INITIALIZER_UNLOCKED;

// Backend: the slave side's output goes to the ring. Never blocks: the
// TTY asked room() first, except for echo, which is cut when full.
static void pty_backend_write(void *dev, const char *bytes, size_t len)
{
    pty_t *pty = dev;
    xSemaphoreTake(pty->lock, portMAX_DELAY);
    size_t n = pty_ring_put(&pty->out, bytes, len);
    xSemaphoreGive(pty->lock);
    if (n < len)
        ESP_LOGW(TAG, "pty%d: output buffer full, dropped %u bytes",
                 pty->number, (unsigned)(len - n));
    if (n > 0) {
        xSemaphoreGive(pty->readable);
        tty_changed();
    }
}

static size_t pty_backend_room(void *dev)
{
    pty_t *pty = dev;
    xSemaphoreTake(pty->lock, portMAX_DELAY);
    size_t room = pty_ring_free(&pty->out);
    xSemaphoreGive(pty->lock);
    return room;
}

static void release(pty_t *pty);

// The last file on the slave side closed.
static void pty_backend_closed(void *dev)
{
    pty_t *pty = dev;
    xSemaphoreTake(pty->lock, portMAX_DELAY);
    pty->slave_open = false;
    xSemaphoreGive(pty->lock);
    ESP_LOGI(TAG, "pty%d: slave side closed", pty->number);
    xSemaphoreGive(pty->readable);
    tty_changed();
    release(pty);
}

static const tty_backend_t pty_backend = {
    .name = "pty", .write = pty_backend_write,
    .room = pty_backend_room, .closed = pty_backend_closed,
};

static void free_slot(pty_t *pty)
{
    if (pty->tty != NULL)
        tty_destroy(pty->tty);
    heap_caps_free(pty->out.data);
    if (pty->lock != NULL)
        vSemaphoreDelete(pty->lock);
    if (pty->readable != NULL)
        vSemaphoreDelete(pty->readable);
    int number = pty->number;
    taskENTER_CRITICAL(&slots_lock);
    *pty = (pty_t){ .number = number };
    taskEXIT_CRITICAL(&slots_lock);
}

static void release(pty_t *pty)
{
    xSemaphoreTake(pty->lock, portMAX_DELAY);
    bool last = --pty->holds == 0;
    xSemaphoreGive(pty->lock);
    if (last) {
        ESP_LOGI(TAG, "pty%d: freed", pty->number);
        free_slot(pty);
    }
}

static pty_t *claim_slot(void)
{
    pty_t *found = NULL;
    taskENTER_CRITICAL(&slots_lock);
    for (int i = 0; i < PTY_MAX && found == NULL; i++) {
        if (!slots[i].used) {
            found = &slots[i];
            found->used = true;
            found->number = i;
        }
    }
    taskEXIT_CRITICAL(&slots_lock);
    return found;
}

int pty_open(unsigned rows, unsigned cols, pty_t **out)
{
    if (rows < 1 || rows > TTY_SIZE_MAX || cols < 1 || cols > TTY_SIZE_MAX)
        return -EINVAL;
    pty_t *pty = claim_slot();
    if (pty == NULL) {
        ESP_LOGW(TAG, "no free pty (%d in use)", PTY_MAX);
        return -ENOSPC;
    }
    // The buffer in PSRAM, like a pipe's: internal RAM is scarce.
    char *data = heap_caps_malloc(PTY_OUTPUT_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    pty_ring_init(&pty->out, data, PTY_OUTPUT_SIZE);
    pty->lock = xSemaphoreCreateMutex();
    pty->readable = xSemaphoreCreateBinary();
    char name[8];
    snprintf(name, sizeof name, "pty%d", pty->number);
    if (data == NULL || pty->lock == NULL || pty->readable == NULL
        || tty_create(name, &pty_backend, pty, &pty->tty) != ESP_OK) {
        ESP_LOGE(TAG, "%s: out of memory", name);
        free_slot(pty);
        return -ENOMEM;
    }
    tty_set_size(pty->tty, rows, cols);
    pty->slave_open = true;
    pty->holds = 2;
    ESP_LOGI(TAG, "%s: open, %ux%u", name, rows, cols);
    *out = pty;
    return 0;
}

tty_t *pty_tty(pty_t *pty)
{
    return pty->tty;
}

ssize_t pty_read(pty_t *pty, void *buf, size_t len, TickType_t timeout)
{
    if (len == 0)
        return 0;
    TimeOut_t start;
    vTaskSetTimeOutState(&start);
    for (;;) {
        xSemaphoreTake(pty->lock, portMAX_DELAY);
        size_t n = pty_ring_get(&pty->out, buf, len);
        bool gone = !pty->slave_open;
        xSemaphoreGive(pty->lock);
        if (n > 0) {
            tty_room_changed(pty->tty);   // slave writers may go on
            return (ssize_t)n;
        }
        if (gone)
            return -EIO;
        if (xTaskCheckForTimeOut(&start, &timeout) == pdTRUE)
            return -EAGAIN;
        xSemaphoreTake(pty->readable, timeout);
    }
}

ssize_t pty_write(pty_t *pty, const void *buf, size_t len, TickType_t timeout)
{
    xSemaphoreTake(pty->lock, portMAX_DELAY);
    bool gone = !pty->slave_open;
    xSemaphoreGive(pty->lock);
    if (gone)
        return -EIO;
    ssize_t n = tty_input_wait(pty->tty, buf, len, timeout);
    return n == TTY_TIMEOUT ? -EAGAIN : n;
}

short pty_poll(pty_t *pty)
{
    xSemaphoreTake(pty->lock, portMAX_DELAY);
    bool buffered = pty_ring_count(&pty->out) > 0;
    bool gone = !pty->slave_open;
    xSemaphoreGive(pty->lock);
    short ready = buffered ? POLLIN : 0;
    if (gone)
        ready |= POLLHUP;
    else if (tty_input_ready(pty->tty))
        ready |= POLLOUT;
    return ready;
}

void pty_close_master(pty_t *pty)
{
    ESP_LOGI(TAG, "pty%d: master side closed", pty->number);
    tty_hang_up(pty->tty);
    release(pty);
}
