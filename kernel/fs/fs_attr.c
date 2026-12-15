// The execute and write bits (fs_file_mode, fs_chmod): FAT's System and
// read-only attributes on the card's mounts, the file table on /sys.
#include <errno.h>
#include <string.h>
#include <sys/stat.h>

#include "esp_log.h"
#include "ff.h"
#include "fs.h"
#include "fs_fat.h"
#include "fs_rom.h"
#include "path.h"

static const char *TAG = "fs";

#define ROM_PATH "/sys"
#define DRIVE_PATH_SIZE (PATH_SIZE + 4)   // "N:" in place of "/sd"

// The path inside /sys ("/sh/ls", or "" for /sys itself), or NULL when full
// is not on /sys.
static const char *rom_path(const char *full)
{
    size_t len = strlen(ROM_PATH);
    if (strncmp(full, ROM_PATH, len) != 0 || (full[len] != '/' && full[len] != '\0'))
        return NULL;
    return full + len;
}

static int fat_errno(FRESULT fr)
{
    switch (fr) {
    case FR_OK:              return 0;
    case FR_NO_FILE:
    case FR_NO_PATH:         return -ENOENT;
    case FR_INVALID_NAME:    return -EINVAL;
    case FR_WRITE_PROTECTED: return -EROFS;
    case FR_DENIED:          return -EACCES;
    default:                 return -EIO;
    }
}

int fs_file_mode(const char *full, mode_t *mode)
{
    const char *in_rom = rom_path(full);
    if (in_rom != NULL)
        return fs_rom_file_mode(in_rom, mode);
    char drive_path[DRIVE_PATH_SIZE];
    if (!fs_fat_drive_path(full, drive_path, sizeof drive_path))
        return -ENOTSUP;
    FILINFO info;
    FRESULT fr = f_stat(drive_path, &info);
    if (fr == FR_INVALID_NAME || (fr == FR_OK && (info.fattrib & AM_DIR)))
        return -ENOTSUP;   // the volume's root ("0:") is not an entry; folders keep 0777
    if (fr != FR_OK)
        return fat_errno(fr);
    *mode = (info.fattrib & AM_RDO) ? 0444 : 0644;
    if (info.fattrib & AM_SYS)
        *mode |= 0111;
    return 0;
}

int fs_chmod(const char *full, mode_t mode)
{
    const char *in_rom = rom_path(full);
    if (in_rom != NULL) {
        mode_t now;
        int err = fs_rom_file_mode(in_rom, &now);
        return err == -ENOENT ? err : -EROFS;
    }
    char drive_path[DRIVE_PATH_SIZE];
    if (!fs_fat_drive_path(full, drive_path, sizeof drive_path))
        return -ENOTSUP;
    FILINFO info;
    FRESULT fr = f_stat(drive_path, &info);
    if (fr == FR_INVALID_NAME || (fr == FR_OK && (info.fattrib & AM_DIR)))
        return 0;   // folders have no bits to change
    if (fr == FR_OK) {
        BYTE attr = (mode & 0111 ? AM_SYS : 0) | (mode & 0222 ? 0 : AM_RDO);
        fr = f_chmod(drive_path, attr, AM_SYS | AM_RDO);
    }
    int err = fat_errno(fr);
    if (err != 0 && err != -ENOENT)
        ESP_LOGW(TAG, "chmod %s: FatFs error %d", full, fr);
    return err;
}
