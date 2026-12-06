// FatFs disk I/O on the SD card, see fs_disk.h.
#include "fs_disk.h"

#include "diskio_impl.h"
#include "esp_log.h"
#include "ff.h"
#include "drivers/sd.h"

static const char *TAG = "fs";

typedef struct {
    uint32_t start;
    uint32_t count;
    bool writable;
} window_t;

static window_t windows[FF_VOLUMES];

static DSTATUS disk_status_of(unsigned char pdrv)
{
    return windows[pdrv].writable ? 0 : STA_PROTECT;
}

static bool in_window(const char *what, unsigned char pdrv, uint32_t sector, UINT count)
{
    const window_t *w = &windows[pdrv];
    if ((uint64_t)sector + count > w->count) {
        ESP_LOGE(TAG, "drive %u: %s of %u sectors at %lu runs past its %lu sectors", pdrv,
                 what, count, (unsigned long)sector, (unsigned long)w->count);
        return false;
    }
    return true;
}

static DRESULT disk_read_window(unsigned char pdrv, unsigned char *buf, uint32_t sector,
                                UINT count)
{
    if (!in_window("read", pdrv, sector, count))
        return RES_PARERR;
    return sd_read(windows[pdrv].start + sector, buf, count) == ESP_OK ? RES_OK : RES_ERROR;
}

static DRESULT disk_write_window(unsigned char pdrv, const unsigned char *buf, uint32_t sector,
                                 UINT count)
{
    if (!windows[pdrv].writable)
        return RES_WRPRT;
    if (!in_window("write", pdrv, sector, count))
        return RES_PARERR;
    return sd_write(windows[pdrv].start + sector, buf, count) == ESP_OK ? RES_OK : RES_ERROR;
}

static DRESULT disk_ioctl_window(unsigned char pdrv, unsigned char cmd, void *buf)
{
    switch (cmd) {
    case CTRL_SYNC:            // sd_write returns when the card has the data
        return RES_OK;
    case GET_SECTOR_COUNT:
        *(LBA_t *)buf = windows[pdrv].count;
        return RES_OK;
    case GET_SECTOR_SIZE:
        *(WORD *)buf = SD_SECTOR_SIZE;
        return RES_OK;
    default:                   // GET_BLOCK_SIZE, TRIM: not supported
        return RES_PARERR;
    }
}

static const ff_diskio_impl_t impl = {
    .init = disk_status_of,    // sd_start() already brought the card up
    .status = disk_status_of,
    .read = disk_read_window,
    .write = disk_write_window,
    .ioctl = disk_ioctl_window,
};

void fs_disk_attach(uint8_t pdrv, uint32_t start, uint32_t count, bool writable)
{
    windows[pdrv] = (window_t){ .start = start, .count = count, .writable = writable };
    ff_diskio_register(pdrv, &impl);
}

void fs_disk_detach(uint8_t pdrv)
{
    ff_diskio_unregister(pdrv);
    windows[pdrv] = (window_t){ 0 };
}
