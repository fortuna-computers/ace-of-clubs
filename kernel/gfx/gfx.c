// The graphics card's protocol, kernel side (gfx.h).
//
// Locks, always taken in this order when nested:
//   open_lock  opens and closes (the open count, the events role)
//   lock       the card's byte stream: one write, mode switch or event
//              read at a time; it keeps each write whole (gpu_transfer
//              locks only per call)
//   ring_lock  the event ring, between the reader task and the events fd
// All are mutexes, so a task frozen by kshell while it holds one is lifted
// by priority inheritance when kshell waits for it.
//
// Every byte the card sends back, during writes and during the reader
// task's no-op reads, goes through one FcParser: idle bytes vanish, each
// completed event is stored whole, as raw bytes, for the events fd.
#include "gfx.h"

#include <errno.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#include "drivers/gpu.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "fortuna_client.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "config.h"
#include "gfx_clock.h"
#include "gfx_events.h"

static const char *TAG = "gfx";

#define READER_STACK      3072
#define READER_PRIO       5      // as the terminal's reader: above programs (1)
#define READ_CHUNK        64     // no-op bytes per read transfer
#define READ_ROUND_CHUNKS 4      // then the lock goes, so writes get in
#define WRITE_CHUNK       1024   // the driver's flow-control chunk
#define INFO_WAIT_MS      200
#define INFO_ATTEMPTS     2
#define TERMINAL_START_MS 100    // the card's terminal starts in this time
#define IDLE_BYTE         0xFF
#define IDLE_PAUSE_MS     10     // IRQ low but only idle bytes: don't spin
#define IRQ_WAIT_MS       1000
#define DRAIN_CHUNKS_MAX  64     // 4 KB: more than the card queues

_Static_assert(GFX_EVENT_EXPOSE == FC_EV_EXPOSE, "the ring knows the Expose type");
_Static_assert(FC_EVENT_MAX_SIZE <= GFX_EVENT_MAX, "an event fits in the ring");

static SemaphoreHandle_t open_lock;
static SemaphoreHandle_t lock;
static SemaphoreHandle_t ring_lock;
static SemaphoreHandle_t arrived;        // given when an event is stored in the ring
static SemaphoreHandle_t info_arrived;   // given on every info event

static int opens;                        // gpu opens (open_lock; read alone by kshell)
static atomic_bool events_open;          // an open reads the events
static void (*change_hook)(void);

// Under lock.
static FcParser parser;
static FcEvent parsed;                   // ~250 bytes: kept off the writers' stacks
static WORD_ALIGNED_ATTR uint8_t tx_buf[WRITE_CHUNK];   // internal RAM: DMA reads it
static WORD_ALIGNED_ATTR uint8_t rx_buf[WRITE_CHUNK];
static uint32_t stream_errors;           // bytes that started no known event
static uint32_t unread_drops;            // events dropped with no events fd
static uint32_t logged_errors, logged_unread, logged_full, logged_full_exposes;

// Under ring_lock.
static gfx_events_t *ring;   // in PSRAM (8 KB), allocated by gfx_init

// Written by the reader task before it gives info_arrived.
static atomic_bool have_info;            // the card answered an info query once
static FcInfo info;

static void store(const uint8_t *event, size_t n)
{
    if (!events_open) {
        unread_drops++;
        return;
    }
    xSemaphoreTake(ring_lock, portMAX_DELAY);
    gfx_events_put(ring, event, n);
    xSemaphoreGive(ring_lock);
    xSemaphoreGive(arrived);
    if (change_hook != NULL)
        change_hook();
}

// Frame n received bytes into events. Under lock.
static void feed(const uint8_t *bytes, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        size_t len = parser.len + 1;   // the event's length, if this byte ends it
        if (!fc_parser_feed(&parser, bytes[i], &parsed))
            continue;
        if (parsed.type == FC_EV_ERROR) {
            stream_errors++;
            continue;
        }
        if (parsed.type == FC_EV_INFO) {
            info = parsed.info;
            have_info = true;
            xSemaphoreGive(info_arrived);
            if (!events_open)
                continue;   // the kernel's own question: no loss
        }
        store(parser.buf, len);
    }
}

// Log events lost since the last report: once per burst, not per event.
// Under lock.
static void report_losses(void)
{
    xSemaphoreTake(ring_lock, portMAX_DELAY);
    uint32_t full = ring->dropped;
    uint32_t full_exposes = ring->dropped_exposes;
    xSemaphoreGive(ring_lock);
    if (stream_errors != logged_errors)
        ESP_LOGW(TAG, "event stream out of step: %lu bytes started no known event (%lu in all)",
                 (unsigned long)(stream_errors - logged_errors), (unsigned long)stream_errors);
    if (full != logged_full)
        ESP_LOGW(TAG, "event ring full: dropped %lu events (%lu in all)",
                 (unsigned long)(full - logged_full), (unsigned long)full);
    if (full_exposes != logged_full_exposes)
        ESP_LOGW(TAG, "event ring full: dropped %lu Exposes (%lu in all): the screen may miss a repaint",
                 (unsigned long)(full_exposes - logged_full_exposes), (unsigned long)full_exposes);
    if (unread_drops != logged_unread)
        ESP_LOGI(TAG, "no events reader: dropped %lu events (%lu in all)",
                 (unsigned long)(unread_drops - logged_unread), (unsigned long)unread_drops);
    logged_errors = stream_errors;
    logged_full = full;
    logged_full_exposes = full_exposes;
    logged_unread = unread_drops;
}

// The card sends each byte 8 transfer bytes late (its SPI TX FIFO), and
// its IRQ goes off once its queue is empty, while the last bytes may still
// wait in that FIFO. They are read now when the stream was still running
// as the transfer ended: mid-event, or its last byte not idle (a 61-byte
// screenshot chunk ends that way after 64 bytes). Under lock.
static bool stream_running(const uint8_t *rx, size_t n)
{
    return parser.len > 0 || (n > 0 && rx[n - 1] != IDLE_BYTE);
}

static void reader_task(void *arg)
{
    (void)arg;
    bool running = false;   // the last read ended with the stream running
    for (;;) {
        if (!running) {
            esp_err_t err = gpu_wait_irq(IRQ_WAIT_MS);
            if (err == ESP_ERR_TIMEOUT)
                continue;
            if (err != ESP_OK) {
                vTaskDelay(pdMS_TO_TICKS(IRQ_WAIT_MS));
                continue;
            }
        }
        bool got = false;
        bool failed = false;
        xSemaphoreTake(lock, portMAX_DELAY);
        running = true;
        for (int i = 0; i < READ_ROUND_CHUNKS && (running || gpu_irq()); i++) {
            if (gpu_transfer(NULL, rx_buf, READ_CHUNK) != ESP_OK) {
                failed = true;
                break;
            }
            for (int k = 0; k < READ_CHUNK; k++)
                got |= rx_buf[k] != IDLE_BYTE;
            feed(rx_buf, READ_CHUNK);
            running = stream_running(rx_buf, READ_CHUNK);
        }
        if (failed)
            running = false;
        report_losses();
        xSemaphoreGive(lock);
        if (failed || !got)
            vTaskDelay(pdMS_TO_TICKS(IDLE_PAUSE_MS));
    }
}

// Send n bytes under lock, framing what comes back. On failure the card is
// resynced, so the next command starts on a clean opcode.
static int send_locked(const uint8_t *bytes, size_t n)
{
    esp_err_t err = ESP_OK;
    size_t done = 0, last = 0;
    while (done < n && err == ESP_OK) {
        size_t k = n - done < WRITE_CHUNK ? n - done : WRITE_CHUNK;
        memcpy(tx_buf, bytes + done, k);
        err = gpu_transfer(tx_buf, rx_buf, k);
        if (err == ESP_OK) {
            feed(rx_buf, k);
            done += k;
            last = k;
        }
    }
    // Events the card queued during the write: their tail, still in its
    // FIFO (stream_running).
    for (int i = 0; i < READ_ROUND_CHUNKS && err == ESP_OK && stream_running(rx_buf, last); i++) {
        err = gpu_transfer(NULL, rx_buf, READ_CHUNK);
        if (err == ESP_OK) {
            feed(rx_buf, READ_CHUNK);
            last = READ_CHUNK;
        }
    }
    report_losses();
    if (err == ESP_OK)
        return 0;
    ESP_LOGE(TAG, "write of %u bytes failed after %u: %s; resyncing the card", (unsigned)n,
             (unsigned)done, esp_err_to_name(err));
    gpu_resync();
    return -EIO;
}

ssize_t gfx_write(const void *buf, size_t n)
{
    if (n == 0)
        return 0;
    xSemaphoreTake(lock, portMAX_DELAY);
    int err = send_locked(buf, n);
    xSemaphoreGive(lock);
    return err == 0 ? (ssize_t)n : err;
}

int gfx_terminal_mode(void)
{
    // The pointer is shown first (the card keeps it across mode switches): a
    // full-screen program may have hidden it and ended without showing it again.
    uint8_t cmd[8];
    int n = fc_pointer(cmd, sizeof cmd, true);
    n += fc_mode_switch(cmd + n, sizeof cmd - (size_t)n, FC_MODE_TERMINAL, FC_RESOLUTION_640X480);
    xSemaphoreTake(lock, portMAX_DELAY);
    int err = 0;
    esp_err_t resync = gpu_resync();
    if (resync != ESP_OK || gpu_busy()) {
        // No card (BUSY reads high), or a stuck one.
        ESP_LOGW(TAG, "card not switched to terminal mode: %s",
                 resync != ESP_OK ? esp_err_to_name(resync) : "BUSY stays high after resync");
        err = -EIO;
    } else {
        err = send_locked(cmd, (size_t)n);
    }
    if (err == 0)
        vTaskDelay(pdMS_TO_TICKS(TERMINAL_START_MS));
    xSemaphoreGive(lock);
    return err;
}

int gfx_terminal_mode_if_free(void)
{
    xSemaphoreTake(open_lock, portMAX_DELAY);
    int err = opens > 0 ? -EBUSY : gfx_terminal_mode();
    xSemaphoreGive(open_lock);
    return err;
}

// Send the info query; with wait, wait for the answer (false if none came).
// Waiting, it asks twice: right after a mode switch the card was seen to
// send 0x00 bytes where idle (0xFF) belongs, which frame as the start of a
// keyboard event and swallow the answer, or make a bogus one (a protocol
// version other than ours: asked again too). See the 9.0.1 commit.
static bool ask_info(bool wait)
{
    for (int attempt = 0; attempt < (wait ? INFO_ATTEMPTS : 1); attempt++) {
        if (gpu_busy())
            return false;   // no card: a write would wait 2 s for BUSY
        uint8_t cmd[2];
        int n = fc_info(cmd, sizeof cmd);
        xSemaphoreTake(info_arrived, 0);   // an answer from before doesn't count
        if (gfx_write(cmd, (size_t)n) < 0)
            return false;
        if (!wait)
            return true;
        bool last = attempt == INFO_ATTEMPTS - 1;
        if (xSemaphoreTake(info_arrived, pdMS_TO_TICKS(INFO_WAIT_MS)) != pdTRUE)
            ESP_LOGW(TAG, "no answer to the info query in %d ms", INFO_WAIT_MS);
        else if (info.protocol_version == FC_PROTOCOL_VERSION || last)
            return true;
        else   // likely framed out of those 0x00 bytes
            ESP_LOGW(TAG, "info answer with protocol %u: asking again", info.protocol_version);
    }
    return false;
}

static void log_info(void)
{
    ESP_LOGI(TAG,
             "graphics card: protocol %u, mode %u, memory %lu KB (%lu KB free), max SPI clock "
             "%u kHz, output %u, %u windows, keyboard %s, mouse %s",
             info.protocol_version, info.mode, (unsigned long)(info.total_memory / 1024),
             (unsigned long)(info.available_memory / 1024), info.max_spi_clock_khz,
             info.output_type, info.max_windows, info.keyboard_connected ? "yes" : "no",
             info.mouse_connected ? "yes" : "no");
    if (info.protocol_version != FC_PROTOCOL_VERSION)
        ESP_LOGW(TAG, "the card speaks protocol %u; the kernel's client library is for %u",
                 info.protocol_version, FC_PROTOCOL_VERSION);
}

// The card's event queue lives across the ESP's resets, so the first bytes
// read after one may be the tail of an event, and framing would start out
// of step (a bogus info event was seen). Read and drop everything queued
// (IRQ high: the queue is empty, the stream on an event boundary) before
// the reader task starts framing.
static void drain_stale_events(void)
{
    int chunks = 0;
    while (gpu_irq() && chunks < DRAIN_CHUNKS_MAX) {
        if (gpu_transfer(NULL, rx_buf, READ_CHUNK) != ESP_OK)
            break;
        chunks++;
    }
    if (chunks > 0)
        ESP_LOGI(TAG, "dropped %d bytes of events queued before this boot%s", chunks * READ_CHUNK,
                 gpu_irq() ? "; the card still has more" : "");
}

void gfx_init(void)
{
    open_lock = xSemaphoreCreateMutex();
    lock = xSemaphoreCreateMutex();
    ring_lock = xSemaphoreCreateMutex();
    arrived = xSemaphoreCreateBinary();
    info_arrived = xSemaphoreCreateBinary();
    if (!open_lock || !lock || !ring_lock || !arrived || !info_arrived) {
        ESP_LOGE(TAG, "no memory for the locks; graphics card unusable");
        abort();
    }
    ring = heap_caps_malloc(sizeof *ring, MALLOC_CAP_SPIRAM);
    if (!ring) {
        ESP_LOGE(TAG, "no memory for the event ring; graphics card unusable");
        abort();
    }
    fc_parser_init(&parser);
    gfx_events_init(ring);
    if (gpu_clock() == 0) {
        ESP_LOGW(TAG, "graphics card link not set up: no graphics");
        return;
    }
    drain_stale_events();
    if (xTaskCreate(reader_task, "gfx_events", READER_STACK, NULL, READER_PRIO, NULL) != pdPASS) {
        ESP_LOGE(TAG, "event reader task not started: no memory");
        abort();
    }
    if (gfx_terminal_mode() != 0 || !ask_info(true)) {
        ESP_LOGW(TAG, "no graphics card (it may start later: a program's open asks again)");
        return;
    }
    log_info();
    // Trusted only from a card that speaks our protocol.
    if (info.protocol_version == FC_PROTOCOL_VERSION && info.max_spi_clock_khz != 0)
        gpu_set_clock(info.max_spi_clock_khz);
}

void gfx_apply_clock_setting(void)
{
    char v[32];
    esp_err_t err = config_get("gpu", "clock_khz", "", v, sizeof v);
    if (err == ESP_OK && v[0] == '\0')
        return;   // not set
    if (gpu_clock() == 0) {
        ESP_LOGD(TAG, "gpu.clock_khz ignored: no graphics card link");
        return;
    }
    uint32_t khz;
    if (err != ESP_OK || !gfx_parse_clock_khz(v, &khz)) {
        ESP_LOGW(TAG, "gpu.clock_khz = \"%s\": not a clock in kHz (100..80000); keeping %lu kHz",
                 v, (unsigned long)gpu_clock());
        return;
    }
    if (gpu_set_clock(khz) == ESP_OK)
        ESP_LOGI(TAG, "SPI clock %lu kHz (gpu.clock_khz; the card advertises %lu kHz)",
                 (unsigned long)gpu_clock(), (unsigned long)info.max_spi_clock_khz);
}

int gfx_open(bool events)
{
    int err = 0;
    xSemaphoreTake(open_lock, portMAX_DELAY);
    if (events && events_open) {
        err = -EBUSY;
    } else if (!have_info) {
        if (gpu_clock() == 0 || !ask_info(true))
            err = -ENODEV;
        else
            log_info();
    }
    if (err == 0) {
        opens++;
        if (events) {
            xSemaphoreTake(ring_lock, portMAX_DELAY);
            gfx_events_clear(ring);
            xSemaphoreGive(ring_lock);
            xSemaphoreTake(arrived, 0);
            events_open = true;
        }
    }
    xSemaphoreGive(open_lock);
    return err;
}

void gfx_close(bool events)
{
    xSemaphoreTake(open_lock, portMAX_DELAY);
    if (events) {
        events_open = false;
        xSemaphoreTake(ring_lock, portMAX_DELAY);
        gfx_events_clear(ring);
        xSemaphoreGive(ring_lock);
    }
    if (--opens == 0 && gfx_terminal_mode() != 0)
        ESP_LOGW(TAG, "last gpu fd closed, but the card did not go back to terminal mode");
    xSemaphoreGive(open_lock);
}

ssize_t gfx_read(void *buf, size_t len, unsigned ticks)
{
    if (len == 0)
        return 0;
    for (;;) {
        xSemaphoreTake(ring_lock, portMAX_DELAY);
        int n = gfx_events_take(ring, buf, len);
        xSemaphoreGive(ring_lock);
        if (n < 0)
            return -EINVAL;
        if (n > 0)
            return n;
        if (ticks == 0 || xSemaphoreTake(arrived, ticks) != pdTRUE)
            return -EAGAIN;
    }
}

bool gfx_readable(void)
{
    xSemaphoreTake(ring_lock, portMAX_DELAY);
    bool ready = ring->count > 0;
    xSemaphoreGive(ring_lock);
    return ready;
}

void gfx_set_change_hook(void (*hook)(void))
{
    change_hook = hook;
}

void gfx_kshell_left(void)
{
    if (__atomic_load_n(&opens, __ATOMIC_RELAXED) > 0 && !ask_info(false))
        ESP_LOGW(TAG, "info query after kshell not sent");
}
