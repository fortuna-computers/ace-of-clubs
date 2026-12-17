// The Ace of Clubs calls of <ace/proc.h>, <ace/tty.h>, <ace/fs.h>,
// <ace/sd.h>, <ace/gpu.h> and <ace/config.h>: thin wrappers over the kernel
// modules. Each copies the kernel's own types into the ABI's (so the
// kernel's may change after the ABI is frozen) and turns esp_err_t into -1
// and errno.
// <ace/utf8.h> and <ace/path.h> need no wrapper: symbols.txt points their
// names straight at lib/, and the checks below keep the types in step.
#include <errno.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>

#include "config.h"
#include "drivers/sd.h"
#include "drivers/temp.h"
#include "drivers/tty.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "file.h"
#include "fs.h"
#include "gfx.h"
#include "mem.h"
#include "path.h"
#include "proc.h"
#include "proc_fd.h"
#include "proc_own.h"
#include "utf8.h"
#include <ace/config.h>
#include <ace/fs.h>
#include <ace/gpu.h>
#include <ace/mem.h>
#include <ace/path.h>
#include <ace/proc.h>
#include <ace/sd.h>
#include <ace/sys.h>
#include <ace/tty.h>
#include <ace/utf8.h>

static const char *TAG = "proc";

// <ace/utf8.h>, <ace/path.h>: the same functions under their ace_ names.
_Static_assert(sizeof(ace_utf8_decoder_t) == sizeof(utf8_decoder_t)
                   && offsetof(ace_utf8_decoder_t, len) == offsetof(utf8_decoder_t, len)
                   && offsetof(ace_utf8_decoder_t, need) == offsetof(utf8_decoder_t, need)
                   && ACE_UTF8_MAX == UTF8_MAX,
               "ace_utf8_decoder_t must match utf8_decoder_t");
_Static_assert(ACE_PATH_SIZE == PATH_SIZE, "ACE_PATH_SIZE");

// esp_err_t to errno for the card calls: the meaning of each code is the
// same across fs.h and sd.h.
static int fail(esp_err_t err, const char *call)
{
    switch (err) {
    case ESP_ERR_NOT_FOUND:     errno = ENODEV; break;   // no card
    case ESP_ERR_INVALID_STATE: errno = EBUSY;  break;   // mounted, files open
    case ESP_ERR_NOT_SUPPORTED: errno = EINVAL; break;   // no FAT, no MBR
    case ESP_ERR_INVALID_SIZE:  errno = EINVAL; break;   // past the end
    case ESP_ERR_INVALID_ARG:   errno = EINVAL; break;   // RAM drive size out of range
    case ESP_ERR_NO_MEM:        errno = ENOMEM; break;   // RAM drive: no PSRAM
    default:                    errno = EIO;    break;
    }
    ESP_LOGW(TAG, "%s: %s", call, esp_err_to_name(err));
    return -1;
}

static void copy_string(char *dst, size_t size, const char *src)
{
    strncpy(dst, src != NULL ? src : "", size - 1);
    dst[size - 1] = '\0';
}

// <ace/proc.h>

_Static_assert(ACE_PROC_NAME_MAX == PROC_NAME_MAX, "ace_proc_info_t.name");
_Static_assert(ACE_PROC_RUNNING == PROC_RUNNING && ACE_PROC_EXITED == PROC_EXITED
                   && ACE_PROC_KILLED == PROC_KILLED,
               "ace_proc_info_t.state");

int proc_ace_proc_list(ace_proc_info_t *out, int max)
{
    proc_info_t list[PROC_MAX];
    size_t count = proc_list(list, PROC_MAX);
    int n = 0;
    for (size_t i = 0; i < count && n < max; i++, n++) {
        ace_proc_info_t *o = &out[n];
        memset(o, 0, sizeof *o);
        o->pid = list[i].pid;
        o->parent = list[i].parent;
        o->pgid = list[i].pgid;
        copy_string(o->name, sizeof o->name, list[i].name);
        o->state = list[i].state;
        o->exit_code = list[i].exit_code;
        o->mem_psram = list[i].mem_psram;
        o->mem_fast = list[i].mem_fast;
        o->threads = list[i].threads;
    }
    return n;
}

static int shut_down(bool reboot)
{
    int err = proc_system_shutdown(reboot);   // returns only on an error
    errno = -err;
    return -1;
}

int proc_ace_reboot(void)
{
    return shut_down(true);
}

int proc_ace_halt(void)
{
    return shut_down(false);
}

// <ace/tty.h>

int proc_ace_tty_is_shown(int fd)
{
    // kshell no longer hides the terminal: while it runs, nothing else does.
    tty_t *tty = proc_tty_at(fd, "ace_tty_is_shown");
    return tty == NULL ? -1 : 1;
}

// <ace/mem.h>

static void copy_heap(ace_heap_info_t *o, mem_kind_t kind)
{
    mem_heap_info_t h;
    mem_heap_info(kind, &h);
    o->total = h.total;
    o->free = h.free;
    o->largest = h.largest;
    o->min_free = h.min_free;
}

int proc_ace_mem_info(ace_mem_info_t *out)
{
    if (out == NULL) {
        errno = EFAULT;
        return -1;
    }
    copy_heap(&out->internal, MEM_FAST);
    copy_heap(&out->psram, MEM_PSRAM);
    return 0;
}

// <ace/sys.h>

int proc_ace_cpu_times(ace_cpu_times_t *out)
{
    if (out == NULL) {
        errno = EFAULT;
        return -1;
    }
    // The idle task's run time is the time the core did nothing; both
    // counters are microseconds from esp_timer (sdkconfig.defaults).
    // The idle counter is only updated when the scheduler switches tasks, so
    // while a core sits in idle it lags and busy = total - idle runs ahead, then
    // falls back at the next sample. Callers subtract two samples (unsigned), so
    // never return less than an earlier call did.
    static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
    static uint64_t last_busy[ACE_CPU_CORES];
    uint64_t total = (uint64_t)esp_timer_get_time();
    for (int core = 0; core < ACE_CPU_CORES; core++) {
        uint64_t idle = ulTaskGetIdleRunTimeCounterForCore(core);
        uint64_t busy = idle >= total ? 0 : total - idle;
        portENTER_CRITICAL(&lock);
        if (busy < last_busy[core])
            busy = last_busy[core];
        last_busy[core] = busy;
        portEXIT_CRITICAL(&lock);
        out->total_us[core] = total;
        out->busy_us[core] = busy;
    }
    return 0;
}

int proc_ace_temperature(int *tenths_c)
{
    if (tenths_c == NULL) {
        errno = EFAULT;
        return -1;
    }
    if (temp_read(tenths_c) != ESP_OK) {
        errno = EIO;
        return -1;
    }
    return 0;
}

// <ace/fs.h>

int proc_ace_fs_mounts(ace_mount_t *out, int max)
{
    fs_mount_t list[FS_MOUNT_MAX];
    size_t count = fs_mounts(list, FS_MOUNT_MAX);
    int n = 0;
    for (size_t i = 0; i < count && n < max; i++, n++) {
        ace_mount_t *o = &out[n];
        memset(o, 0, sizeof *o);
        copy_string(o->path, sizeof o->path, list[i].path);
        o->slot = list[i].slot == FS_SLOT_NONE ? -1 : list[i].slot;
        copy_string(o->type, sizeof o->type, list[i].type);
        o->size = list[i].size;
        o->free = list[i].free;
        o->read_only = list[i].read_only;
    }
    return n;
}

int proc_ace_fs_mount(void)
{
    esp_err_t err = fs_mount_sd();
    return err == ESP_OK ? 0 : fail(err, "ace_fs_mount");
}

int proc_ace_fs_eject(bool force)
{
    esp_err_t err = fs_unmount_sd(force);
    return err == ESP_OK ? 0 : fail(err, "ace_fs_eject");
}

int proc_ace_fs_open_files(void)
{
    return fs_sd_open_files();
}

int proc_ace_fs_format(void)
{
    esp_err_t err = fs_format_sd();
    if (err == ESP_ERR_INVALID_SIZE) {   // too small for FAT32
        errno = ENOSPC;
        ESP_LOGW(TAG, "ace_fs_format: card too small for FAT32");
        return -1;
    }
    return err == ESP_OK ? 0 : fail(err, "ace_fs_format");
}

int proc_ace_fs_partitions(ace_partition_t *out, int max)
{
    fs_partition_t list[FS_PARTITION_MAX];
    size_t count = 0;
    esp_err_t err = fs_partitions(list, &count);
    if (err != ESP_OK)
        return fail(err, "ace_fs_partitions");
    int n = 0;
    for (size_t i = 0; i < count && n < max; i++, n++) {
        ace_partition_t *o = &out[n];
        memset(o, 0, sizeof *o);
        o->slot = list[i].slot;
        o->type = list[i].type;
        o->start = list[i].start;
        o->count = list[i].count;
        copy_string(o->skip, sizeof o->skip, list[i].skip);
    }
    return n;
}

int proc_ace_fs_ram_create(uint32_t bytes)
{
    esp_err_t err = fs_ram_create(bytes);
    if (err == ESP_ERR_INVALID_STATE) {   // the card's calls say EBUSY; here it exists
        errno = EEXIST;
        return -1;
    }
    return err == ESP_OK ? 0 : fail(err, "ace_fs_ram_create");
}

int proc_ace_fs_ram_delete(bool force)
{
    esp_err_t err = fs_ram_delete(force);
    return err == ESP_OK ? 0 : fail(err, "ace_fs_ram_delete");
}

// <ace/sd.h>

_Static_assert(ACE_SD_SECTOR_SIZE == SD_SECTOR_SIZE, "sector size");

bool proc_ace_sd_present(void)
{
    return sd_present();
}

// The raw calls start the card on demand. Once mounted it is started; after
// an eject it stays started, so a card swapped since is not noticed until
// the next mount (OPEN_QUESTIONS).
static esp_err_t card_info(sd_info_t *info)
{
    esp_err_t err = sd_info(info);
    if (err == ESP_ERR_INVALID_STATE) {
        err = sd_start();
        if (err == ESP_OK)
            err = sd_info(info);
    }
    return err;
}

int proc_ace_sd_info(ace_sd_info_t *out)
{
    if (out == NULL) {
        errno = EFAULT;
        return -1;
    }
    sd_info_t info;
    esp_err_t err = card_info(&info);
    if (err != ESP_OK)
        return fail(err, "ace_sd_info");
    memset(out, 0, sizeof *out);
    copy_string(out->type, sizeof out->type, info.type);
    out->sector_count = info.sector_count;
    out->freq_khz = info.freq_khz;
    out->manufacturer = info.manufacturer;
    copy_string(out->oem, sizeof out->oem, info.oem);
    copy_string(out->name, sizeof out->name, info.name);
    out->revision = info.revision;
    out->serial = info.serial;
    out->year = info.year;
    out->month = info.month;
    return 0;
}

int proc_ace_sd_read(uint32_t sector, void *buf, size_t count)
{
    sd_info_t info;
    esp_err_t err = card_info(&info);
    if (err == ESP_OK)
        err = sd_read(sector, buf, count);
    return err == ESP_OK ? 0 : fail(err, "ace_sd_read");
}

int proc_ace_sd_write(uint32_t sector, const void *buf, size_t count)
{
    // FatFs caches sectors it read: writing under a mounted volume corrupts it.
    if (fs_sd_mounted()) {
        errno = EBUSY;
        ESP_LOGW(TAG, "ace_sd_write at sector %lu refused: the card is mounted",
                 (unsigned long)sector);
        return -1;
    }
    sd_info_t info;
    esp_err_t err = card_info(&info);
    if (err == ESP_OK)
        err = sd_write(sector, buf, count);
    return err == ESP_OK ? 0 : fail(err, "ace_sd_write");
}

// <ace/gpu.h>

int proc_ace_gpu_terminal_mode(void)
{
    int err = gfx_terminal_mode_if_free();
    if (err == 0)
        return 0;
    ESP_LOGW(TAG, "ace_gpu_terminal_mode: %s", strerror(-err));
    errno = -err;
    return -1;
}

int proc_ace_gpu_open(int flags)
{
    if ((flags & ~ACE_GPU_EVENTS) != 0) {
        errno = EINVAL;
        return -1;
    }
    file_t *f;
    int err = file_open_gfx((flags & ACE_GPU_EVENTS) != 0, &f);
    if (err != 0) {
        errno = -err;
        return -1;
    }
    proc_rec_t *rec = proc_lock_self();
    int fd = rec != NULL ? proc_fd_add(rec->fds, f) : -ESRCH;
    proc_unlock();
    if (fd < 0) {
        file_close(f);
        errno = -fd;
        return -1;
    }
    return fd;
}

// <ace/config.h>

_Static_assert(ACE_CONFIG_NAME_MAX == CONFIG_NAME_MAX
                   && ACE_CONFIG_VALUE_MAX == CONFIG_VALUE_MAX,
               "ace_config_entry_t sizes");

// esp_err_t to errno for the config calls; too_big is what
// ESP_ERR_INVALID_SIZE means for the call (a buffer, a file).
static int config_fail(esp_err_t err, int too_big)
{
    switch (err) {
    case ESP_ERR_INVALID_ARG:  errno = EINVAL;  break;
    case ESP_ERR_INVALID_SIZE: errno = too_big; break;
    case ESP_ERR_NOT_FOUND:    errno = ENODEV;  break;   // no /sd
    case ESP_ERR_NO_MEM:       errno = ENOMEM;  break;
    default:                   errno = EIO;     break;   // logged by config
    }
    return -1;
}

int proc_ace_config_has(const char *section, const char *key)
{
    bool found;
    esp_err_t err = config_has(section, key, &found);
    return err == ESP_OK ? (found ? 1 : 0) : config_fail(err, EINVAL);
}

int proc_ace_config_get(const char *section, const char *key, const char *dflt,
                        char *buf, size_t size)
{
    esp_err_t err = config_get(section, key, dflt, buf, size);
    return err == ESP_OK ? 0 : config_fail(err, ERANGE);
}

int proc_ace_config_set(const char *section, const char *key, const char *value)
{
    esp_err_t err = config_set(section, key, value);
    return err == ESP_OK ? 0 : config_fail(err, EFBIG);
}

int proc_ace_config_unset(const char *section, const char *key)
{
    esp_err_t err = config_unset(section, key);
    return err == ESP_OK ? 0 : config_fail(err, EFBIG);
}

int proc_ace_config_entry(int i, ace_config_entry_t *out)
{
    if (out == NULL) {
        errno = EFAULT;
        return -1;
    }
    config_entry_t e;
    esp_err_t err = i < 0 ? ESP_ERR_NOT_FOUND : config_entry((size_t)i, &e);
    if (err == ESP_ERR_NOT_FOUND) {   // here: past the end
        errno = ENOENT;
        return -1;
    }
    if (err != ESP_OK)
        return config_fail(err, EINVAL);
    memset(out, 0, sizeof *out);
    copy_string(out->section, sizeof out->section, e.section);
    copy_string(out->key, sizeof out->key, e.key);
    copy_string(out->value, sizeof out->value, e.value);
    out->from_sd = e.from_sd;
    return 0;
}
