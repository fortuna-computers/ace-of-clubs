// The RAM drive: a block of PSRAM formatted as FAT and mounted at /tmp like a
// card partition (fs.c), through a diskio that is a memcpy into the block.
#include "fs.h"

#include <stdlib.h>
#include <string.h>

#include "diskio_impl.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "ff.h"
#include "fs_fat.h"
#include "fs_ram.h"

static const char *TAG = "fs";

#define RAM_PATH   "/tmp"
#define SECTOR     512

static struct {
    bool used;
    uint8_t pdrv;
    uint8_t *block;
    uint32_t sectors;
    const char *type;
} ram;

static DSTATUS ram_status(unsigned char pdrv)
{
    return 0;
}

static bool in_block(const char *what, uint32_t sector, UINT count)
{
    if ((uint64_t)sector + count > ram.sectors) {
        ESP_LOGE(TAG, RAM_PATH ": %s of %u sectors at %lu runs past its %lu sectors", what,
                 count, (unsigned long)sector, (unsigned long)ram.sectors);
        return false;
    }
    return true;
}

static DRESULT ram_read(unsigned char pdrv, unsigned char *buf, uint32_t sector, UINT count)
{
    if (!in_block("read", sector, count))
        return RES_PARERR;
    memcpy(buf, ram.block + (size_t)sector * SECTOR, (size_t)count * SECTOR);
    return RES_OK;
}

static DRESULT ram_write(unsigned char pdrv, const unsigned char *buf, uint32_t sector,
                         UINT count)
{
    if (!in_block("write", sector, count))
        return RES_PARERR;
    memcpy(ram.block + (size_t)sector * SECTOR, buf, (size_t)count * SECTOR);
    return RES_OK;
}

static DRESULT ram_ioctl(unsigned char pdrv, unsigned char cmd, void *buf)
{
    switch (cmd) {
    case CTRL_SYNC:
        return RES_OK;
    case GET_SECTOR_COUNT:
        *(LBA_t *)buf = ram.sectors;
        return RES_OK;
    case GET_SECTOR_SIZE:
        *(WORD *)buf = SECTOR;
        return RES_OK;
    default:
        return RES_PARERR;
    }
}

static const ff_diskio_impl_t impl = {
    .init = ram_status,
    .status = ram_status,
    .read = ram_read,
    .write = ram_write,
    .ioctl = ram_ioctl,
};

esp_err_t fs_ram_create(uint32_t bytes)
{
    if (bytes < FS_RAM_MIN || bytes > FS_RAM_MAX) {
        ESP_LOGW(TAG, RAM_PATH ": size %lu is outside %d..%d", (unsigned long)bytes,
                 FS_RAM_MIN, FS_RAM_MAX);
        return ESP_ERR_INVALID_ARG;
    }
    if (ram.used)
        return ESP_ERR_INVALID_STATE;
    bytes = (bytes + FS_RAM_ALIGN - 1) & ~(uint32_t)(FS_RAM_ALIGN - 1);

    uint8_t *block = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
    void *work = malloc(FORMAT_WORK);
    if (block == NULL || work == NULL) {
        ESP_LOGE(TAG, RAM_PATH ": no memory for %lu KB", (unsigned long)bytes / 1024);
        free(block);
        free(work);
        return ESP_ERR_NO_MEM;
    }

    uint8_t pdrv;
    esp_err_t err = ff_diskio_get_drive(&pdrv);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, RAM_PATH ": no free FatFs drive (CONFIG_FATFS_VOLUME_COUNT)");
        free(block);
        free(work);
        return err;
    }
    ram.block = block;
    ram.sectors = bytes / SECTOR;
    ram.pdrv = pdrv;
    ff_diskio_register(pdrv, &impl);

    char drv[3];
    fs_fat_drive_name(drv, pdrv);
    // FM_SFD: no partition table, the block is the volume.
    MKFS_PARM options = { .fmt = FM_ANY | FM_SFD, .n_fat = 1, .au_size = 1024 };
    FRESULT fr = f_mkfs(drv, &options, work, FORMAT_WORK);
    free(work);
    if (fr != FR_OK) {
        ESP_LOGE(TAG, RAM_PATH ": f_mkfs failed (FatFs error %d)", fr);
        err = ESP_FAIL;
        goto undo_diskio;
    }

    esp_vfs_fat_conf_t conf = { .base_path = RAM_PATH, .fat_drive = drv,
                                .max_files = MAX_OPEN_FILES };
    FATFS *fatfs = NULL;
    err = esp_vfs_fat_register(&conf, &fatfs);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, RAM_PATH ": VFS registration failed: %s", esp_err_to_name(err));
        goto undo_diskio;
    }
    fr = f_mount(fatfs, drv, 1);
    if (fr != FR_OK) {
        ESP_LOGE(TAG, RAM_PATH ": mount failed (FatFs error %d)", fr);
        esp_vfs_fat_unregister_path(RAM_PATH);
        err = ESP_FAIL;
        goto undo_diskio;
    }

    ram.type = fs_fat_type_name(fatfs->fs_type);
    ram.used = true;
    ESP_LOGI(TAG, RAM_PATH ": RAM drive, %lu KB, %s", (unsigned long)bytes / 1024, ram.type);
    return ESP_OK;

undo_diskio:
    ff_diskio_unregister(pdrv);
    free(block);
    ram.block = NULL;
    return err;
}

esp_err_t fs_ram_delete(bool force)
{
    if (!ram.used)
        return ESP_OK;
    int open = fs_fat_open_fds(RAM_PATH, NULL, 0);
    if (open != 0 && !force) {
        ESP_LOGW(TAG, RAM_PATH ": delete refused: %s", open > 0 ? "files open"
                                                                : "can't tell whether files are open");
        return ESP_ERR_INVALID_STATE;
    }
    fs_fat_close_files(RAM_PATH);

    char drv[3];
    fs_fat_drive_name(drv, ram.pdrv);
    f_mount(NULL, drv, 0);
    esp_vfs_fat_unregister_path(RAM_PATH);
    ff_diskio_unregister(ram.pdrv);
    free(ram.block);
    ESP_LOGI(TAG, RAM_PATH ": RAM drive deleted");
    ram.used = false;
    ram.block = NULL;
    return ESP_OK;
}

size_t fs_ram_size(void)
{
    return ram.used ? (size_t)ram.sectors * SECTOR : 0;
}

bool fs_ram_info(fs_mount_t *out)
{
    if (!ram.used)
        return false;
    *out = (fs_mount_t){ .slot = FS_SLOT_NONE, .type = ram.type,
                         .size = (uint64_t)ram.sectors * SECTOR, .read_only = false };
    strlcpy(out->path, RAM_PATH, sizeof out->path);
    uint64_t total;
    if (esp_vfs_fat_info(RAM_PATH, &total, &out->free) != ESP_OK)
        out->free = 0;
    return true;
}

bool fs_ram_drive_path(const char *full, char *out, size_t size)
{
    const size_t len = strlen(RAM_PATH);
    if (!ram.used || strncmp(full, RAM_PATH, len) != 0 || (full[len] != '/' && full[len] != '\0'))
        return false;
    char drv[3];
    fs_fat_drive_name(drv, ram.pdrv);
    return (size_t)snprintf(out, size, "%s%s", drv, full + len) < size;
}
