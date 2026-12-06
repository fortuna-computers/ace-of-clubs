// Graphics card link over SPI2, on top of ESP-IDF's SPI master driver. This
// file owns the pins, the bus lock and the pin-edge interrupts; the chunking
// and BUSY flow control live in gpu_flow.c.
#include "drivers/gpu.h"

#include <string.h>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "gpu_flow.h"

static const char *TAG = "gpu";

#define GPU_SPI_HOST    SPI2_HOST
#define PIN_CS          GPIO_NUM_10   // SPI2's IO_MUX pins: up to 80 MHz
#define PIN_MOSI        GPIO_NUM_11
#define PIN_CLK         GPIO_NUM_12
#define PIN_MISO        GPIO_NUM_13
#define PIN_IRQ         GPIO_NUM_14   // from the card, low = events waiting
#define PIN_BUSY        GPIO_NUM_18   // from the card, high = busy
#define PIN_RESYNC      GPIO_NUM_21   // to the card, low pulse = resync
#define PIN_BEEP        GPIO_NUM_38   // from the card, high = play the bell

#define SPI_MODE        3             // the card's SPI block needs it (see its DECISIONS.md)
#define BUSY_TIMEOUT_MS 2000
#define RESYNC_PULSE_US 10
#define CLOCK_MIN_KHZ   100
#define CLOCK_MAX_KHZ   80000

static bool initialized;
static SemaphoreHandle_t lock;          // one transfer (or resync, or clock change) at a time
static SemaphoreHandle_t irq_edge;      // given on IRQ's falling edge
static SemaphoreHandle_t ready_edge;    // given on BUSY's falling edge
static spi_device_handle_t device;
static uint32_t clock_khz;

// Sent when the caller has nothing to send: 0xFF is the card's no-op.
// Static, so it is in internal RAM, where DMA can read it.
static WORD_ALIGNED_ATTR uint8_t idle_bytes[GPU_CHUNK_BYTES];

static void IRAM_ATTR edge_isr(void *arg)
{
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR((SemaphoreHandle_t)arg, &woken);
    if (woken)
        portYIELD_FROM_ISR();
}

// Sleep until pin reads level, woken by edge (given on the edge towards
// level). Draining edge first and checking the level after means an edge
// can't be missed between the check and the sleep.
static esp_err_t wait_level(gpio_num_t pin, int level, SemaphoreHandle_t edge,
                            uint32_t timeout_ms)
{
    TickType_t start = xTaskGetTickCount();
    TickType_t limit = pdMS_TO_TICKS(timeout_ms);
    xSemaphoreTake(edge, 0);
    while (gpio_get_level(pin) != level) {
        TickType_t elapsed = xTaskGetTickCount() - start;
        if (elapsed >= limit)
            return ESP_ERR_TIMEOUT;
        xSemaphoreTake(edge, limit - elapsed);
    }
    return ESP_OK;
}

static esp_err_t add_device(uint32_t khz)
{
    spi_device_interface_config_t config = {
        .mode = SPI_MODE,
        .clock_speed_hz = (int)(khz * 1000),
        .spics_io_num = PIN_CS,
        .queue_size = 1,
    };
    esp_err_t err = spi_bus_add_device(GPU_SPI_HOST, &config, &device);
    if (err != ESP_OK)
        return err;
    int actual_khz = 0;
    spi_device_get_actual_freq(device, &actual_khz);
    clock_khz = (uint32_t)actual_khz;
    return ESP_OK;
}

static esp_err_t setup_pins(void)
{
    // The card has 10 kOhm pull-ups on IRQ and BUSY; ours too, so with no
    // card the link reads "busy, no events" instead of floating.
    gpio_config_t inputs = {
        .pin_bit_mask = (1ULL << PIN_IRQ) | (1ULL << PIN_BUSY),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .intr_type = GPIO_INTR_NEGEDGE,
    };
    esp_err_t err = gpio_config(&inputs);
    if (err != ESP_OK)
        return err;

    // BEEP floats while the card resets; the pull-down keeps that silent.
    gpio_config_t beep = {
        .pin_bit_mask = 1ULL << PIN_BEEP,
        .mode = GPIO_MODE_INPUT,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
    };
    err = gpio_config(&beep);
    if (err != ESP_OK)
        return err;

    // Idle high before it becomes an output, so the card sees no pulse.
    gpio_set_level(PIN_RESYNC, 1);
    gpio_config_t output = {
        .pin_bit_mask = 1ULL << PIN_RESYNC,
        .mode = GPIO_MODE_OUTPUT,
    };
    err = gpio_config(&output);
    if (err != ESP_OK)
        return err;

    // Another driver may have installed the shared GPIO interrupt service.
    err = gpio_install_isr_service(0);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE)
        return err;
    err = gpio_isr_handler_add(PIN_IRQ, edge_isr, irq_edge);
    if (err != ESP_OK)
        return err;
    return gpio_isr_handler_add(PIN_BUSY, edge_isr, ready_edge);
}

esp_err_t gpu_init(void)
{
    if (initialized)
        return ESP_OK;

    memset(idle_bytes, 0xFF, sizeof idle_bytes);
    lock = xSemaphoreCreateMutex();
    irq_edge = xSemaphoreCreateBinary();
    ready_edge = xSemaphoreCreateBinary();
    if (!lock || !irq_edge || !ready_edge) {
        ESP_LOGE(TAG, "no memory for the link's semaphores");
        return ESP_ERR_NO_MEM;
    }

    // IOMUX_PINS makes the setup fail, not fall back to the slower GPIO
    // matrix, if the pins are ever changed to non-IO_MUX ones.
    spi_bus_config_t bus = {
        .mosi_io_num = PIN_MOSI,
        .miso_io_num = PIN_MISO,
        .sclk_io_num = PIN_CLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = GPU_CHUNK_BYTES,
        .flags = SPICOMMON_BUSFLAG_MASTER | SPICOMMON_BUSFLAG_IOMUX_PINS,
    };
    esp_err_t err = spi_bus_initialize(GPU_SPI_HOST, &bus, SPI_DMA_CH_AUTO);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SPI2 bus setup failed: %s", esp_err_to_name(err));
        return err;
    }
    err = add_device(GPU_DEFAULT_CLOCK_KHZ);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SPI2 device setup at %u kHz failed: %s", GPU_DEFAULT_CLOCK_KHZ,
                 esp_err_to_name(err));
        return err;
    }
    err = setup_pins();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "side pin setup failed: %s", esp_err_to_name(err));
        return err;
    }

    initialized = true;
    ESP_LOGI(TAG, "ready on SPI2 mode %d at %lu kHz (CS %d, MOSI %d, CLK %d, MISO %d, "
             "IRQ %d, BUSY %d, RESYNC %d, BEEP %d); card %s", SPI_MODE, (unsigned long)clock_khz,
             PIN_CS, PIN_MOSI, PIN_CLK, PIN_MISO, PIN_IRQ, PIN_BUSY, PIN_RESYNC, PIN_BEEP,
             gpu_busy() ? "busy or absent" : "ready");
    return ESP_OK;
}

static int flow_wait_ready(void *ctx)
{
    (void)ctx;
    return wait_level(PIN_BUSY, 0, ready_edge, BUSY_TIMEOUT_MS);
}

static int flow_exchange(void *ctx, const uint8_t *tx, uint8_t *rx, size_t n)
{
    (void)ctx;
    // spi_device_transmit sleeps until the DMA is done (about 7 ms per KB at
    // 1.2 MHz), so other tasks run meanwhile.
    spi_transaction_t t = {
        .length = n * 8,
        .tx_buffer = tx ? tx : idle_bytes,
        .rx_buffer = rx,
    };
    return spi_device_transmit(device, &t);
}

esp_err_t gpu_transfer(const void *tx, void *rx, size_t n)
{
    if (!initialized)
        return ESP_ERR_INVALID_STATE;
    if (n == 0)
        return ESP_OK;

    gpu_flow_t flow = { .wait_ready = flow_wait_ready, .exchange = flow_exchange };
    size_t done;
    xSemaphoreTake(lock, portMAX_DELAY);
    esp_err_t err = gpu_flow_transfer(&flow, tx, rx, n, &done);
    xSemaphoreGive(lock);

    if (err == ESP_ERR_TIMEOUT)
        ESP_LOGE(TAG, "card busy (or absent) for %d ms; sent %u of %u bytes",
                 BUSY_TIMEOUT_MS, (unsigned)done, (unsigned)n);
    else if (err != ESP_OK)
        ESP_LOGE(TAG, "SPI transfer failed after %u of %u bytes: %s",
                 (unsigned)done, (unsigned)n, esp_err_to_name(err));
    return err;
}

bool gpu_irq(void)
{
    return initialized && gpio_get_level(PIN_IRQ) == 0;
}

bool gpu_busy(void)
{
    return initialized && gpio_get_level(PIN_BUSY) == 1;
}

esp_err_t gpu_wait_irq(uint32_t timeout_ms)
{
    if (!initialized)
        return ESP_ERR_INVALID_STATE;
    return wait_level(PIN_IRQ, 0, irq_edge, timeout_ms);
}

esp_err_t gpu_resync(void)
{
    if (!initialized)
        return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(lock, portMAX_DELAY);
    gpio_set_level(PIN_RESYNC, 0);
    esp_rom_delay_us(RESYNC_PULSE_US);
    gpio_set_level(PIN_RESYNC, 1);
    xSemaphoreGive(lock);
    ESP_LOGI(TAG, "resync pulse sent");
    return ESP_OK;
}

esp_err_t gpu_set_clock(uint32_t khz)
{
    if (!initialized)
        return ESP_ERR_INVALID_STATE;
    if (khz < CLOCK_MIN_KHZ || khz > CLOCK_MAX_KHZ)
        return ESP_ERR_INVALID_ARG;

    xSemaphoreTake(lock, portMAX_DELAY);
    uint32_t old_khz = clock_khz;
    esp_err_t err = spi_bus_remove_device(device);
    if (err == ESP_OK) {
        err = add_device(khz);
        if (err != ESP_OK && add_device(old_khz) != ESP_OK)
            initialized = false;   // no device on the bus: fail every call from now on
    }
    xSemaphoreGive(lock);

    if (err != ESP_OK)
        ESP_LOGE(TAG, "clock change to %lu kHz failed: %s%s", (unsigned long)khz,
                 esp_err_to_name(err), initialized ? "" : "; link is down");
    else
        ESP_LOGI(TAG, "clock %lu kHz (asked for %lu)", (unsigned long)clock_khz,
                 (unsigned long)khz);
    return err;
}

uint32_t gpu_clock(void)
{
    return initialized ? clock_khz : 0;
}

esp_err_t gpu_terminal_mode(void)
{
    esp_err_t err = gpu_resync();
    if (err != ESP_OK)
        return err;
    if (gpu_busy())
        return ESP_ERR_INVALID_STATE;
    static const uint8_t mode_terminal[] = { 0x01, 0x00 };   // mode switch: terminal
    err = gpu_transfer(mode_terminal, NULL, sizeof mode_terminal);
    if (err != ESP_OK)
        return err;
    vTaskDelay(pdMS_TO_TICKS(100));
    return ESP_OK;
}
