// The ROM disk: a read-only VFS driver at /sys over the image in the `rom`
// flash partition (kernel/tools/mkrom.py writes it; the format is read by
// fs_rom_dir.c). The partition is mapped through the flash MMU at mount, so a
// read is a memcpy from the mapped flash. A file stored compressed (mkrom.py,
// DECISIONS "Compressed files on the ROM disk (16.61)") is inflated whole into
// a PSRAM buffer at open and read from there until close.
#include "fs_rom.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_partition.h"
#include "miniz.h"   // the chip ROM's tinfl
#include "esp_vfs.h"
#include "esp_vfs_ops.h"
#include "freertos/FreeRTOS.h"
#include "fs_rom_dir.h"

static const char *TAG = "fs";

#define ROM_PATH      "/sys"
#define MAX_OPEN_FILES 8   // each costs only a table slot

typedef struct {
    const fs_rom_file_t *file;   // NULL: slot free
    uint8_t *buf;                // the inflated bytes of a compressed file; else NULL
    uint64_t pos;
} open_file_t;

// What opendir returns: the VFS's DIR header first, then our cursor.
typedef struct {
    DIR dir;
    size_t next;                 // cursor for fs_rom_dir_next
    char path[2 * FS_ROM_NAME_MAX + 2];   // the directory: "" or "/test"
    struct dirent entry;
} rom_dir_t;

static open_file_t open_files[MAX_OPEN_FILES];
static portMUX_TYPE open_files_lock = portMUX_INITIALIZER_UNLOCKED;
static bool mounted;
static fs_rom_file_t *files;      // the image's table, built once at mount
static size_t file_count;
static uint64_t total_size;
static fs_rom_header_t header;
static char error[96];            // why the last fs_mount_rom() refused

static void fill_stat(const fs_rom_file_t *f, struct stat *st)
{
    memset(st, 0, sizeof *st);
    if (f == NULL) {
        st->st_mode = S_IFDIR | 0555;
    } else {
        st->st_mode = S_IFREG | (f->exec ? 0555 : 0444);
        st->st_size = f->size;
    }
    // st_mtime 0: no date (ls shows it blank).
}

static open_file_t *get_open(int fd)
{
    if (fd < 0 || fd >= MAX_OPEN_FILES || open_files[fd].file == NULL) {
        errno = EBADF;
        return NULL;
    }
    return &open_files[fd];
}

// Inflate compressed file f into a new PSRAM buffer; NULL with errno set (and
// the reason logged) on failure. The decompressor (~11 KB) is on the heap, not
// the stack: the caller is a program's task.
static uint8_t *inflate_file(const fs_rom_file_t *f)
{
    uint8_t *buf = heap_caps_malloc(f->size, MALLOC_CAP_SPIRAM);
    tinfl_decompressor *d = malloc(sizeof *d);
    if (buf == NULL || d == NULL) {
        ESP_LOGE(TAG, ROM_PATH "/%s: no memory to inflate %u bytes", f->name, (unsigned)f->size);
        free(buf);
        free(d);
        errno = ENOMEM;
        return NULL;
    }
    tinfl_init(d);
    size_t in_len = f->stored, out_len = f->size;
    tinfl_status st = tinfl_decompress(d, f->data, &in_len, buf, buf, &out_len,
                                       TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_COMPUTE_ADLER32 |
                                           TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
    free(d);
    if (st != TINFL_STATUS_DONE || out_len != f->size) {
        ESP_LOGE(TAG, ROM_PATH "/%s: inflate failed (status %d, %u of %u bytes)", f->name, (int)st,
                 (unsigned)out_len, (unsigned)f->size);
        free(buf);
        errno = EIO;
        return NULL;
    }
    return buf;
}

static int rom_open(void *ctx, const char *path, int flags, int mode)
{
    (void)ctx;
    (void)mode;
    if ((flags & O_ACCMODE) != O_RDONLY || (flags & (O_CREAT | O_TRUNC))) {
        errno = EROFS;
        return -1;
    }
    if (fs_rom_is_root(path) || fs_rom_is_dir(files, file_count, path)) {
        errno = EISDIR;
        return -1;
    }
    const fs_rom_file_t *f = fs_rom_find(files, file_count, path);
    if (f == NULL) {
        errno = ENOENT;
        return -1;
    }
    uint8_t *buf = NULL;   // inflate before taking a slot: not inside the critical section
    if (f->compressed && (buf = inflate_file(f)) == NULL)
        return -1;
    int fd = -1;
    taskENTER_CRITICAL(&open_files_lock);
    for (int i = 0; i < MAX_OPEN_FILES; i++) {
        if (open_files[i].file == NULL) {
            open_files[i] = (open_file_t){ .file = f, .buf = buf, .pos = 0 };
            fd = i;
            break;
        }
    }
    taskEXIT_CRITICAL(&open_files_lock);
    if (fd < 0) {
        free(buf);
        ESP_LOGW(TAG, ROM_PATH "%s: all %d open files in use", path, MAX_OPEN_FILES);
        errno = ENFILE;
    }
    return fd;
}

// Copy up to len bytes of the open file at offset: from the inflated buffer
// when there is one, else straight from the mapped flash.
static size_t read_at(const open_file_t *o, uint64_t offset, void *dst, size_t len)
{
    if (o->buf == NULL)
        return fs_rom_read(o->file, offset, dst, len);
    if (offset >= o->file->size)
        return 0;
    size_t left = (size_t)(o->file->size - offset);
    if (len > left)
        len = left;
    memcpy(dst, o->buf + offset, len);
    return len;
}

static ssize_t rom_read(void *ctx, int fd, void *dst, size_t size)
{
    (void)ctx;
    open_file_t *o = get_open(fd);
    if (o == NULL)
        return -1;
    size_t n = read_at(o, o->pos, dst, size);
    o->pos += n;
    return (ssize_t)n;
}

static ssize_t rom_pread(void *ctx, int fd, void *dst, size_t size, off_t offset)
{
    (void)ctx;
    open_file_t *o = get_open(fd);
    if (o == NULL)
        return -1;
    if (offset < 0) {
        errno = EINVAL;
        return -1;
    }
    return (ssize_t)read_at(o, (uint64_t)offset, dst, size);
}

static off_t rom_lseek(void *ctx, int fd, off_t offset, int whence)
{
    (void)ctx;
    open_file_t *o = get_open(fd);
    if (o == NULL)
        return -1;
    int64_t base;
    switch (whence) {
    case SEEK_SET: base = 0; break;
    case SEEK_CUR: base = (int64_t)o->pos; break;
    case SEEK_END: base = o->file->size; break;
    default: errno = EINVAL; return -1;
    }
    int64_t pos = base + offset;
    if (pos < 0) {
        errno = EINVAL;
        return -1;
    }
    o->pos = (uint64_t)pos;
    return (off_t)pos;
}

static int rom_close(void *ctx, int fd)
{
    (void)ctx;
    open_file_t *o = get_open(fd);
    if (o == NULL)
        return -1;
    free(o->buf);
    o->buf = NULL;
    o->file = NULL;
    return 0;
}

static int rom_fstat(void *ctx, int fd, struct stat *st)
{
    (void)ctx;
    open_file_t *o = get_open(fd);
    if (o == NULL)
        return -1;
    fill_stat(o->file, st);
    return 0;
}

static int rom_stat(void *ctx, const char *path, struct stat *st)
{
    (void)ctx;
    if (fs_rom_is_root(path) || fs_rom_is_dir(files, file_count, path)) {
        fill_stat(NULL, st);
        return 0;
    }
    const fs_rom_file_t *f = fs_rom_find(files, file_count, path);
    if (f == NULL) {
        errno = ENOENT;
        return -1;
    }
    fill_stat(f, st);
    return 0;
}

static int rom_access(void *ctx, const char *path, int amode)
{
    struct stat st;
    if (rom_stat(ctx, path, &st) != 0)
        return -1;
    if (amode & W_OK) {
        errno = EROFS;
        return -1;
    }
    if ((amode & X_OK) && !(st.st_mode & 0111)) {
        errno = EACCES;
        return -1;
    }
    return 0;
}

static DIR *rom_opendir(void *ctx, const char *path)
{
    (void)ctx;
    if (!fs_rom_is_root(path) && !fs_rom_is_dir(files, file_count, path)) {
        errno = fs_rom_find(files, file_count, path) ? ENOTDIR : ENOENT;
        return NULL;
    }
    rom_dir_t *d = calloc(1, sizeof *d);
    if (d == NULL) {
        errno = ENOMEM;
        return NULL;
    }
    strlcpy(d->path, path, sizeof d->path);   // is_dir already limited its length
    return &d->dir;
}

static struct dirent *rom_readdir(void *ctx, DIR *pdir)
{
    (void)ctx;
    rom_dir_t *d = (rom_dir_t *)pdir;
    const fs_rom_file_t *f;
    if (!fs_rom_dir_next(files, file_count, d->path, &d->next, d->entry.d_name, &f))
        return NULL;   // end, errno unchanged
    d->entry.d_ino = (ino_t)d->next;
    d->entry.d_type = f ? DT_REG : DT_DIR;
    return &d->entry;
}

static long rom_telldir(void *ctx, DIR *pdir)
{
    (void)ctx;
    return (long)((rom_dir_t *)pdir)->next;
}

static void rom_seekdir(void *ctx, DIR *pdir, long offset)
{
    (void)ctx;
    if (offset >= 0)
        ((rom_dir_t *)pdir)->next = (size_t)offset;
}

static int rom_closedir(void *ctx, DIR *pdir)
{
    (void)ctx;
    free(pdir);
    return 0;
}

static const esp_vfs_dir_ops_t rom_dir_ops = {
    .stat_p = rom_stat,
    .access_p = rom_access,
    .opendir_p = rom_opendir,
    .readdir_p = rom_readdir,
    .telldir_p = rom_telldir,
    .seekdir_p = rom_seekdir,
    .closedir_p = rom_closedir,
};

static const esp_vfs_fs_ops_t rom_ops = {
    .open_p = rom_open,
    .read_p = rom_read,
    .pread_p = rom_pread,
    .lseek_p = rom_lseek,
    .close_p = rom_close,
    .fstat_p = rom_fstat,
    .dir = &rom_dir_ops,
};

static esp_err_t refuse(esp_err_t err, const char *fmt, const char *detail)
{
    snprintf(error, sizeof error, fmt, detail);
    ESP_LOGE(TAG, ROM_PATH ": %s", error);
    return err;
}

// Map the `rom` partition and check its image; fills files, file_count, header.
static esp_err_t map_image(void)
{
    const esp_partition_t *part =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)0x40, "rom");
    if (part == NULL)
        return refuse(ESP_ERR_NOT_FOUND, "no `rom` partition (%s): run make flash", "table");

    // Map the header first, to learn the image's size: the flash window is
    // shared with the app and PSRAM, so the whole partition is not mapped.
    const void *ptr;
    esp_partition_mmap_handle_t handle;
    size_t head = part->size < 65536 ? part->size : 65536;
    esp_err_t err = esp_partition_mmap(part, 0, head, ESP_PARTITION_MMAP_DATA, &ptr, &handle);
    if (err != ESP_OK)
        return refuse(err, "ROM partition not mapped: %s", esp_err_to_name(err));
    char reason[80];
    // Only the header is read here; len = the partition's size makes the check
    // "the image fits its partition" (fs_rom_image_header compares image_size to it).
    bool ok = head >= FS_ROM_HEADER_SIZE &&
              fs_rom_image_header(ptr, part->size, FS_ROM_KERNEL_API, &header, reason, sizeof reason);
    esp_partition_munmap(handle);
    if (!ok) {
        if (head < FS_ROM_HEADER_SIZE)
            snprintf(reason, sizeof reason, "partition too small");
        char hint[sizeof reason + 16];
        snprintf(hint, sizeof hint, "%s: run make flash", reason);
        return refuse(ESP_ERR_INVALID_VERSION, "ROM image refused: %s", hint);
    }

    err = esp_partition_mmap(part, 0, header.image_size, ESP_PARTITION_MMAP_DATA, &ptr, &handle);
    if (err != ESP_OK)
        return refuse(err, "ROM image not mapped: %s", esp_err_to_name(err));
    files = malloc((header.count ? header.count : 1) * sizeof *files);
    if (files == NULL) {
        esp_partition_munmap(handle);
        return refuse(ESP_ERR_NO_MEM, "ROM file table: %s", "out of memory");
    }
    if (!fs_rom_image_files(ptr, header.image_size, &header, files, reason, sizeof reason)) {
        free(files);
        files = NULL;
        esp_partition_munmap(handle);
        return refuse(ESP_ERR_INVALID_STATE, "ROM image refused: %s", reason);
    }
    file_count = header.count;   // the mapping stays for the whole run
    total_size = fs_rom_total_size(files, file_count);
    ESP_LOGI(TAG, "rom partition at 0x%x mapped at %p, %u bytes", (unsigned)part->address, ptr,
             (unsigned)header.image_size);
    return ESP_OK;
}

const char *fs_rom_error(void)
{
    return error;
}

size_t fs_rom_image_size(void)
{
    return mounted ? header.image_size : 0;
}

esp_err_t fs_mount_rom(void)
{
    if (mounted)
        return ESP_ERR_INVALID_STATE;
    esp_err_t err = map_image();
    if (err != ESP_OK)
        return err;
    // READONLY_FS: the VFS itself answers EROFS to write, unlink, mkdir...
    err = esp_vfs_register_fs(ROM_PATH, &rom_ops,
                              ESP_VFS_FLAG_CONTEXT_PTR | ESP_VFS_FLAG_STATIC |
                                  ESP_VFS_FLAG_READONLY_FS,
                              NULL);
    if (err != ESP_OK)
        return refuse(err, "VFS registration failed: %s", esp_err_to_name(err));
    mounted = true;
    ESP_LOGI(TAG, ROM_PATH ": %u files, %llu bytes, image of %s, read-only", (unsigned)file_count,
             (unsigned long long)total_size, header.built);
    return ESP_OK;
}

int fs_rom_file_mode(const char *path, mode_t *mode)
{
    if (!mounted || fs_rom_is_root(path) || fs_rom_is_dir(files, file_count, path))
        return -ENOTSUP;
    const fs_rom_file_t *f = fs_rom_find(files, file_count, path);
    if (f == NULL)
        return -ENOENT;
    struct stat st;
    fill_stat(f, &st);
    *mode = st.st_mode & 0777;
    return 0;
}

bool fs_rom_info(fs_mount_t *out)
{
    if (!mounted)
        return false;
    *out = (fs_mount_t){
        .slot = FS_SLOT_NONE,
        .type = "ROM",
        .size = total_size,
        .read_only = true,
    };
    strlcpy(out->path, ROM_PATH, sizeof out->path);
    return true;
}
