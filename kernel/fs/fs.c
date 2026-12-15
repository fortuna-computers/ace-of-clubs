// File system: SD card partitions mounted into ESP-IDF's VFS through FatFs.
// fs_mbr.c finds the partitions, fs_disk.c gives FatFs a window of the card
// per partition, and this file ties each window to a VFS path. The ROM disk
// is fs_rom.c.
#include "fs.h"
#include "file.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "diskio_impl.h"
#include "esp_log.h"
#include "esp_vfs.h"
#include "esp_vfs_fat.h"
#include "ff.h"
#include "fs_disk.h"
#include "fs_fat.h"
#include "fs_fds.h"
#include "fs_mbr.h"
#include "fs_rom.h"
#include "drivers/sd.h"

static const char *TAG = "fs";

#define MAX_OPEN_FILES 16     // per partition; each costs a FatFs FIL (~550 bytes)
#define FORMAT_WORK    16384  // f_mkfs work buffer: bigger writes the FAT faster
#define FD_DUMP_SIZE   4096   // esp_vfs_dump_fds() text: about 22 bytes per open fd
#define FD_MAX         (FS_PARTITION_MAX * MAX_OPEN_FILES)

typedef struct {
    bool used;
    uint8_t pdrv;            // FatFs physical (= logical) drive
    fs_mount_t info;
} mount_t;

static mount_t mounts[FS_PARTITION_MAX];

_Static_assert(FS_MBR_SLOTS <= FS_PARTITION_MAX, "fs_partitions() needs room for every MBR slot");

static void drive_name(char out[3], uint8_t pdrv)
{
    out[0] = (char)('0' + pdrv);
    out[1] = ':';
    out[2] = '\0';
}

static const char *fat_type_name(BYTE fs_type)
{
    switch (fs_type) {
    case FS_FAT12: return "FAT12";
    case FS_FAT16: return "FAT16";
    case FS_FAT32: return "FAT32";
    default:       return "?";
    }
}

// Mount one partition at path. On failure everything it set up is undone.
static esp_err_t mount_volume(mount_t *m, const fs_mbr_volume_t *v, const char *path)
{
    uint8_t pdrv;
    esp_err_t err = ff_diskio_get_drive(&pdrv);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "%s: no free FatFs drive (CONFIG_FATFS_VOLUME_COUNT)", path);
        return err;
    }
    fs_disk_attach(pdrv, v->start, v->count, true);

    char drv[3];
    drive_name(drv, pdrv);
    esp_vfs_fat_conf_t conf = { .base_path = path, .fat_drive = drv,
                                .max_files = MAX_OPEN_FILES };
    FATFS *fatfs = NULL;
    err = esp_vfs_fat_register(&conf, &fatfs);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "%s: VFS registration failed: %s", path, esp_err_to_name(err));
        fs_disk_detach(pdrv);
        return err;
    }

    FRESULT fr = f_mount(fatfs, drv, 1);
    if (fr != FR_OK) {
        // FR_NO_FILESYSTEM (13) is the usual one: no FAT boot sector there.
        ESP_LOGE(TAG, "%s: slot %u is not a mountable FAT volume (FatFs error %d)", path,
                 v->slot, fr);
        esp_vfs_fat_unregister_path(path);
        fs_disk_detach(pdrv);
        return ESP_FAIL;
    }

    m->used = true;
    m->pdrv = pdrv;
    m->info = (fs_mount_t){
        .slot = v->slot,
        .type = fat_type_name(fatfs->fs_type),
        .size = (uint64_t)v->count * SD_SECTOR_SIZE,
        .read_only = false,
    };
    strlcpy(m->info.path, path, sizeof m->info.path);
    ESP_LOGI(TAG, "%s: slot %u, %s, sectors %lu..%lu, read-write", path, v->slot,
             m->info.type, (unsigned long)v->start, (unsigned long)(v->start + v->count - 1));
    return ESP_OK;
}

static void unmount_volume(mount_t *m)
{
    char drv[3];
    drive_name(drv, m->pdrv);
    f_mount(NULL, drv, 0);
    esp_vfs_fat_unregister_path(m->info.path);
    fs_disk_detach(m->pdrv);
    ESP_LOGI(TAG, "%s: unmounted", m->info.path);
    m->used = false;
}

bool fs_fat_drive_path(const char *full, char *out, size_t size)
{
    for (int i = 0; i < FS_PARTITION_MAX; i++) {
        if (!mounts[i].used)
            continue;
        size_t len = strlen(mounts[i].info.path);
        if (strncmp(full, mounts[i].info.path, len) != 0 || (full[len] != '/' && full[len] != '\0'))
            continue;
        char drv[3];
        drive_name(drv, mounts[i].pdrv);
        return (size_t)snprintf(out, size, "%s%s", drv, full + len) < size;
    }
    return false;
}

bool fs_sd_mounted(void)
{
    for (int i = 0; i < FS_PARTITION_MAX; i++)
        if (mounts[i].used)
            return true;
    return false;
}

// Read sector 0 of the started card and find its volumes.
static esp_err_t read_table(fs_mbr_volume_t volumes[FS_MBR_SLOTS], int *count)
{
    sd_info_t card;
    esp_err_t err = sd_info(&card);
    if (err != ESP_OK)
        return err;
    static uint8_t sector[SD_SECTOR_SIZE];
    err = sd_read(0, sector, 1);
    if (err != ESP_OK)
        return err;
    *count = fs_mbr_find_volumes(sector, card.sector_count, volumes);
    if (*count < 0) {
        ESP_LOGW(TAG, "sector 0 is neither an MBR nor a FAT boot sector (no 55 AA)");
        return ESP_ERR_NOT_SUPPORTED;
    }
    return ESP_OK;
}

esp_err_t fs_partitions(fs_partition_t out[FS_PARTITION_MAX], size_t *count)
{
    *count = 0;
    // A mounted card is already started; restarting it under FatFs is not safe.
    if (!fs_sd_mounted()) {
        esp_err_t err = sd_start();
        if (err != ESP_OK)
            return err;
    }
    fs_mbr_volume_t volumes[FS_MBR_SLOTS];
    int found;
    esp_err_t err = read_table(volumes, &found);
    if (err != ESP_OK)
        return err;
    for (int i = 0; i < found; i++) {
        const fs_mbr_volume_t *v = &volumes[i];
        out[i] = (fs_partition_t){ .slot = v->slot, .type = v->type, .start = v->start,
                                   .count = v->count, .skip = v->skip };
    }
    *count = (size_t)found;
    return ESP_OK;
}

esp_err_t fs_mount_sd(void)
{
    if (fs_sd_mounted())
        return ESP_ERR_INVALID_STATE;

    esp_err_t err = sd_start();
    if (err != ESP_OK)
        return err;
    fs_mbr_volume_t volumes[FS_MBR_SLOTS];
    int count;
    err = read_table(volumes, &count);
    if (err != ESP_OK)
        return err;

    // Names go to FAT partitions in table order, so a partition that fails
    // to mount does not rename the ones after it.
    int fat_seen = 0;
    int mounted = 0;
    esp_err_t last_error = ESP_ERR_NOT_SUPPORTED;
    for (int i = 0; i < count; i++) {
        const fs_mbr_volume_t *v = &volumes[i];
        if (v->skip != NULL) {
            ESP_LOGI(TAG, "slot %u (type %02X): %s, skipped", v->slot, v->type, v->skip);
            continue;
        }
        char path[16];   // room for any int, so the compiler sees no truncation
        if (fat_seen == 0)
            strlcpy(path, "/sd", sizeof path);
        else
            snprintf(path, sizeof path, "/sd%d", fat_seen + 1);
        fat_seen++;

        err = mount_volume(&mounts[mounted], v, path);
        if (err == ESP_OK)
            mounted++;
        else
            last_error = err;
    }
    if (mounted == 0) {
        ESP_LOGW(TAG, "no FAT partition mounted");
        return last_error;
    }
    return ESP_OK;
}

// The fds open on the mount at path, from a dump of the VFS's fd table:
// fills fds[] (up to max) and returns how many there are, or -1 if the
// table could not be dumped.
static int open_fds(const char *path, int *fds, size_t max)
{
    char *dump = calloc(1, FD_DUMP_SIZE);
    if (dump == NULL) {
        ESP_LOGE(TAG, "%s: no memory to read the open files", path);
        return -1;
    }
    // One byte short of the buffer, so the text always ends in a NUL.
    FILE *f = fmemopen(dump, FD_DUMP_SIZE - 1, "w");
    if (f == NULL) {
        ESP_LOGE(TAG, "%s: no memory to read the open files", path);
        free(dump);
        return -1;
    }
    esp_vfs_dump_fds(f);
    long length = ftell(f);
    fclose(f);
    int count = -1;
    if (length >= FD_DUMP_SIZE - 1)
        ESP_LOGE(TAG, "%s: fd table larger than %d bytes (FD_DUMP_SIZE)", path, FD_DUMP_SIZE);
    else
        count = (int)fs_fds_find(dump, path, fds, max);
    free(dump);
    return count;
}

int fs_sd_open_files(void)
{
    int total = 0;
    for (int i = 0; i < FS_PARTITION_MAX; i++) {
        if (!mounts[i].used)
            continue;
        int count = open_fds(mounts[i].info.path, NULL, 0);
        if (count < 0)
            return -1;
        total += count;
    }
    return total;
}

// Close every file still open on the mount, so FatFs writes what it holds.
static void close_open_files(const mount_t *m)
{
    // Files opened through the file module first: their nodes keep the fd
    // numbers, which must not outlive the mount (a reused number would send
    // a holder's I/O to another file).
    int detached = file_vfs_detach(m->info.path);
    if (detached > 0)
        ESP_LOGW(TAG, "%s: detached %d open files", m->info.path, detached);
    int fds[FD_MAX];
    int count = open_fds(m->info.path, fds, FD_MAX);
    if (count > FD_MAX)
        count = FD_MAX;
    for (int i = 0; i < count; i++) {
        ESP_LOGW(TAG, "%s: closing fd %d, still open", m->info.path, fds[i]);
        if (close(fds[i]) != 0)
            ESP_LOGE(TAG, "%s: closing fd %d failed", m->info.path, fds[i]);
    }
}

esp_err_t fs_unmount_sd(bool force)
{
    int open = fs_sd_open_files();
    if (open != 0 && !force) {
        if (open > 0)
            ESP_LOGW(TAG, "unmount refused: %d files open on the card", open);
        else
            ESP_LOGW(TAG, "unmount refused: can't tell whether files are open");
        return ESP_ERR_INVALID_STATE;
    }
    for (int i = 0; i < FS_PARTITION_MAX; i++) {
        if (mounts[i].used) {
            close_open_files(&mounts[i]);
            unmount_volume(&mounts[i]);
        }
    }
    return ESP_OK;
}

esp_err_t fs_format_sd(void)
{
    fs_unmount_sd(true);   // the card is erased anyway
    esp_err_t err = sd_start();
    if (err != ESP_OK)
        return err;
    sd_info_t card;
    err = sd_info(&card);
    if (err != ESP_OK)
        return err;

    static uint8_t mbr[SD_SECTOR_SIZE];
    if (!fs_mbr_build(mbr, card.sector_count)) {
        ESP_LOGE(TAG, "format: card of %lu sectors has no room for a partition",
                 (unsigned long)card.sector_count);
        return ESP_ERR_INVALID_SIZE;
    }
    ESP_LOGI(TAG, "format: new MBR, FAT32 partition at sector %u", FS_MBR_ALIGN);
    err = sd_write(0, mbr, 1);
    if (err != ESP_OK)
        return err;

    uint8_t pdrv;
    err = ff_diskio_get_drive(&pdrv);
    if (err != ESP_OK)
        return err;
    void *work = malloc(FORMAT_WORK);
    if (work == NULL) {
        ESP_LOGE(TAG, "format: no memory for the %d-byte work buffer", FORMAT_WORK);
        return ESP_ERR_NO_MEM;
    }
    fs_disk_attach(pdrv, FS_MBR_ALIGN, card.sector_count - FS_MBR_ALIGN, true);

    // FM_SFD: the window is the partition, so FatFs must not write a
    // partition table of its own. Data area aligned like the partition.
    MKFS_PARM options = { .fmt = FM_FAT32 | FM_SFD, .n_fat = 2, .align = FS_MBR_ALIGN };
    char drv[3];
    drive_name(drv, pdrv);
    FRESULT fr = f_mkfs(drv, &options, work, FORMAT_WORK);

    fs_disk_detach(pdrv);
    free(work);
    if (fr == FR_MKFS_ABORTED) {
        ESP_LOGE(TAG, "format: card too small for FAT32");
        return ESP_ERR_INVALID_SIZE;
    }
    if (fr != FR_OK) {
        ESP_LOGE(TAG, "format: f_mkfs failed (FatFs error %d)", fr);
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "format: done");
    return ESP_OK;
}

size_t fs_mounts(fs_mount_t *out, size_t max)
{
    size_t n = 0;
    // "/sys" sorts before "/sd", "/sd2"...
    if (n < max && fs_rom_info(&out[n]))
        n++;
    for (int i = 0; i < FS_PARTITION_MAX && n < max; i++) {
        if (!mounts[i].used)
            continue;
        out[n] = mounts[i].info;
        uint64_t total;
        esp_err_t err = esp_vfs_fat_info(out[n].path, &total, &out[n].free);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "%s: free space unknown: %s", out[n].path, esp_err_to_name(err));
            out[n].free = 0;
        }
        n++;
    }
    return n;
}
