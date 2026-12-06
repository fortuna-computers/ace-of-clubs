// SD card driver over SPI, on top of ESP-IDF's sdspi host and sdmmc protocol
// code. This file only owns the pins, the card's lifetime and the checks at
// the interface; sdmmc does the SD commands.
#include "drivers/sd.h"

#include <string.h>

#include "driver/gpio.h"
#include "driver/sdspi_host.h"
#include "driver/spi_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "sd_protocol_defs.h"
#include "sdmmc_cmd.h"

static const char *TAG = "sd";

#define SD_SPI_HOST SPI3_HOST
#define PIN_CLK     GPIO_NUM_4
#define PIN_MISO    GPIO_NUM_5    // card DAT0
#define PIN_MOSI    GPIO_NUM_6    // card CMD
#define PIN_CS      GPIO_NUM_7    // card DAT3
#define PIN_DETECT  GPIO_NUM_17   // high when a card is in (pull-up on the breakout)

static bool initialized;
static bool started;
static sdmmc_host_t host;
static sdspi_dev_handle_t device;
static bool device_added;
static sdmmc_card_t card;

// One card command sequence at a time: FatFs volumes (one per partition)
// and programs' raw reads (ace_sd_read) can reach the card from several
// tasks at once, and a multi-sector transfer is several SPI transactions.
static SemaphoreHandle_t lock;
static StaticSemaphore_t lock_buf;

esp_err_t sd_init(void)
{
    if (initialized)
        return ESP_OK;
    lock = xSemaphoreCreateMutexStatic(&lock_buf);

    spi_bus_config_t bus = {
        .mosi_io_num = PIN_MOSI,
        .miso_io_num = PIN_MISO,
        .sclk_io_num = PIN_CLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 4096,
    };
    esp_err_t err = spi_bus_initialize(SD_SPI_HOST, &bus, SPI_DMA_CH_AUTO);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SPI3 bus setup failed: %s", esp_err_to_name(err));
        return err;
    }

    // The breakout grounds DET with no card and pulls it up with one, so no
    // internal pull is needed.
    gpio_config_t detect = {
        .pin_bit_mask = 1ULL << PIN_DETECT,
        .mode = GPIO_MODE_INPUT,
    };
    err = gpio_config(&detect);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "card-detect pin setup failed: %s", esp_err_to_name(err));
        return err;
    }

    err = sdspi_host_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "sdspi host setup failed: %s", esp_err_to_name(err));
        return err;
    }

    initialized = true;
    ESP_LOGI(TAG, "ready on SPI3 (CLK %d, MISO %d, MOSI %d, CS %d, DET %d)",
             PIN_CLK, PIN_MISO, PIN_MOSI, PIN_CS, PIN_DETECT);
    return ESP_OK;
}

bool sd_present(void)
{
    return gpio_get_level(PIN_DETECT) == 1;
}

static esp_err_t start_locked(void)
{
    // Starting again (e.g. after a card swap) begins from a fresh device.
    started = false;
    if (device_added) {
        sdspi_host_remove_device(device);
        device_added = false;
    }

    if (!sd_present()) {
        ESP_LOGW(TAG, "no card in the slot");
        return ESP_ERR_NOT_FOUND;
    }

    sdspi_device_config_t config = SDSPI_DEVICE_CONFIG_DEFAULT();
    config.host_id = SD_SPI_HOST;
    config.gpio_cs = PIN_CS;
    esp_err_t err = sdspi_host_init_device(&config, &device);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "adding the card to SPI3 failed: %s", esp_err_to_name(err));
        return err;
    }
    device_added = true;

    host = (sdmmc_host_t)SDSPI_HOST_DEFAULT();
    host.slot = device;
    memset(&card, 0, sizeof card);
    err = sdmmc_card_init(&host, &card);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "card init failed: %s", esp_err_to_name(err));
        return err;
    }

    started = true;
    ESP_LOGI(TAG, "card started: %s, %lu sectors, %d kHz", card.cid.name,
             (unsigned long)card.csd.capacity, card.real_freq_khz);
    return ESP_OK;
}

esp_err_t sd_start(void)
{
    if (!initialized) {
        ESP_LOGE(TAG, "sd_start before sd_init");
        return ESP_ERR_INVALID_STATE;
    }
    xSemaphoreTake(lock, portMAX_DELAY);
    esp_err_t err = start_locked();
    xSemaphoreGive(lock);
    return err;
}

esp_err_t sd_info(sd_info_t *info)
{
    if (!started)
        return ESP_ERR_INVALID_STATE;

    memset(info, 0, sizeof *info);
    info->type = (card.ocr & SD_OCR_SDHC_CAP) ? "SDHC/SDXC" : "SDSC";
    info->sector_count = (uint32_t)card.csd.capacity;
    info->freq_khz = (uint32_t)card.real_freq_khz;
    info->manufacturer = (uint8_t)card.cid.mfg_id;
    // The OEM ID is two ASCII characters packed into 16 bits.
    info->oem[0] = (char)((card.cid.oem_id >> 8) & 0xFF);
    info->oem[1] = (char)(card.cid.oem_id & 0xFF);
    strncpy(info->name, card.cid.name, sizeof info->name - 1);
    info->revision = (uint8_t)card.cid.revision;
    info->serial = (uint32_t)card.cid.serial;
    // Manufacture date: 8 bits of years since 2000, then 4 bits of month.
    info->year = (uint16_t)(2000 + ((card.cid.date >> 4) & 0xFF));
    info->month = (uint8_t)(card.cid.date & 0xF);
    return ESP_OK;
}

// Checks shared by sd_read and sd_write: card started, sectors on the card.
static esp_err_t check_access(const char *what, uint32_t sector, size_t count)
{
    if (!started)
        return ESP_ERR_INVALID_STATE;
    if ((uint64_t)sector + count > (uint64_t)card.csd.capacity) {
        ESP_LOGE(TAG, "%s of %u sectors at %lu runs past the card's %lu sectors", what,
                 (unsigned)count, (unsigned long)sector, (unsigned long)card.csd.capacity);
        return ESP_ERR_INVALID_SIZE;
    }
    return ESP_OK;
}

esp_err_t sd_read(uint32_t sector, void *buf, size_t count)
{
    if (!initialized)
        return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(lock, portMAX_DELAY);
    esp_err_t err = check_access("read", sector, count);
    if (err == ESP_OK && count > 0)
        err = sdmmc_read_sectors(&card, buf, sector, count);
    xSemaphoreGive(lock);
    if (err != ESP_OK)
        ESP_LOGE(TAG, "read of %u sectors at %lu failed: %s", (unsigned)count,
                 (unsigned long)sector, esp_err_to_name(err));
    return err;
}

esp_err_t sd_write(uint32_t sector, const void *buf, size_t count)
{
    if (!initialized)
        return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(lock, portMAX_DELAY);
    esp_err_t err = check_access("write", sector, count);
    if (err == ESP_OK && count > 0)
        err = sdmmc_write_sectors(&card, buf, sector, count);
    xSemaphoreGive(lock);
    if (err != ESP_OK)
        ESP_LOGE(TAG, "write of %u sectors at %lu failed: %s", (unsigned)count,
                 (unsigned long)sector, esp_err_to_name(err));
    return err;
}
