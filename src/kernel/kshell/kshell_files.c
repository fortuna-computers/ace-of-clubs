// kshell's file commands: ls, cat, catb, cd, pwd, mkdir, rm, rmdir, write,
// mount, eject, part, format.
// Files are reached through the VFS with plain libc calls; the fs module
// only mounts and formats the card.
#include "kshell_files.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "fs.h"
#include "kshell_format.h"
#include "kshell_line.h"
#include "kshell_path.h"
#include "drivers/sd.h"

// kshell's current directory. "/" is not a real directory (the VFS has no
// root); kshell shows the mount points there.
static char cwd[KSHELL_PATH_MAX] = "/";

const char *kshell_cwd(void)
{
    return cwd;
}

// Resolve a command's path argument (NULL: the current directory) into
// out, or print why it can't be.
static bool resolve(tty_t *tty, const char *cmd, const char *arg, char *out)
{
    if (kshell_path_resolve(cwd, arg != NULL ? arg : "", out, KSHELL_PATH_MAX))
        return true;
    kshell_print(tty, "%s: path too long (at most %d characters)\n", cmd, KSHELL_PATH_MAX - 1);
    return false;
}

static bool is_directory(const char *path)
{
    if (strcmp(path, "/") == 0)
        return true;
    DIR *dir = opendir(path);
    if (dir == NULL)
        return false;
    closedir(dir);
    return true;
}

// One ls line: date, size (or <DIR>), name.
static void print_entry(tty_t *tty, const char *name, const struct stat *st)
{
    struct tm tm;
    localtime_r(&st->st_mtime, &tm);
    char when[20] = "";
    // FAT dates start in 1980; an all-zero date (no clock when the file
    // was written) comes out earlier and is shown blank.
    if (tm.tm_year >= 80)
        strftime(when, sizeof when, "%Y-%m-%d %H:%M", &tm);
    if (S_ISDIR(st->st_mode))
        kshell_print(tty, "%-16s  %10s  %s\n", when, "<DIR>", name);
    else
        kshell_print(tty, "%-16s  %10llu  %s\n", when, (unsigned long long)st->st_size, name);
}

static void list_root(tty_t *tty)
{
    fs_mount_t mounts[FS_MOUNT_MAX];
    size_t count = fs_mounts(mounts, FS_MOUNT_MAX);
    if (count == 0)
        kshell_print(tty, "nothing mounted (see mount)\n");
    for (size_t i = 0; i < count; i++)
        kshell_print(tty, "%16s  %10s  %s\n", "", "<DIR>", mounts[i].path + 1);
}

void kshell_cmd_ls(tty_t *tty, int argc, char **argv)
{
    if (argc > 2) {
        kshell_print(tty, "usage: ls [PATH]\n");
        return;
    }
    char path[KSHELL_PATH_MAX];
    if (!resolve(tty, "ls", argc == 2 ? argv[1] : NULL, path))
        return;
    if (strcmp(path, "/") == 0) {
        list_root(tty);
        return;
    }

    DIR *dir = opendir(path);
    if (dir == NULL) {
        struct stat st;
        if (stat(path, &st) != 0) {
            kshell_print(tty, "ls: %s: %s\n", path, strerror(errno));
            return;
        }
        print_entry(tty, path, &st);
        return;
    }
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        char full[KSHELL_PATH_MAX];
        struct stat st;
        if (snprintf(full, sizeof full, "%s/%s", path, entry->d_name) >= (int)sizeof full ||
            stat(full, &st) != 0) {
            kshell_print(tty, "%16s  %10s  %s\n", "", "?", entry->d_name);
            continue;
        }
        print_entry(tty, entry->d_name, &st);
    }
    closedir(dir);
}

// Open the file named by a cat/catb argument, or print why not.
static FILE *open_file(tty_t *tty, const char *cmd, const char *arg)
{
    char path[KSHELL_PATH_MAX];
    if (!resolve(tty, cmd, arg, path))
        return NULL;
    if (is_directory(path)) {
        kshell_print(tty, "%s: %s: is a directory\n", cmd, path);
        return NULL;
    }
    FILE *f = fopen(path, "rb");
    if (f == NULL)
        kshell_print(tty, "%s: %s: %s\n", cmd, path, strerror(errno));
    return f;
}

void kshell_cmd_cat(tty_t *tty, int argc, char **argv)
{
    if (argc != 2) {
        kshell_print(tty, "usage: cat FILE\n");
        return;
    }
    FILE *f = open_file(tty, "cat", argv[1]);
    if (f == NULL)
        return;
    static char buf[512];   // static: keeps the task stack small
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0)
        tty_write(tty, buf, n);
    if (ferror(f))
        kshell_print(tty, "\ncat: read error: %s\n", strerror(errno));
    fclose(f);
}

void kshell_cmd_catb(tty_t *tty, int argc, char **argv)
{
    if (argc != 2) {
        kshell_print(tty, "usage: catb FILE\n");
        return;
    }
    FILE *f = open_file(tty, "catb", argv[1]);
    if (f == NULL)
        return;
    // The address column is the offset in the file.
    uint8_t bytes[KSHELL_HEXDUMP_BYTES];
    uint32_t offset = 0;
    size_t n;
    while ((n = fread(bytes, 1, sizeof bytes, f)) > 0) {
        char line[KSHELL_HEXDUMP_LINE];
        size_t len = kshell_hexdump_line(line, offset, bytes, n);
        line[len++] = '\n';
        tty_write(tty, line, len);
        offset += (uint32_t)n;
    }
    if (ferror(f))
        kshell_print(tty, "catb: read error: %s\n", strerror(errno));
    fclose(f);
}

void kshell_cmd_cd(tty_t *tty, int argc, char **argv)
{
    if (argc > 2) {
        kshell_print(tty, "usage: cd [DIR]\n");
        return;
    }
    char path[KSHELL_PATH_MAX];
    if (!resolve(tty, "cd", argc == 2 ? argv[1] : "/", path))
        return;
    if (!is_directory(path)) {
        kshell_print(tty, "cd: %s: not a directory\n", path);
        return;
    }
    strcpy(cwd, path);
}

void kshell_cmd_pwd(tty_t *tty, int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        kshell_print(tty, "usage: pwd\n");
        return;
    }
    kshell_print(tty, "%s\n", cwd);
}

void kshell_cmd_mkdir(tty_t *tty, int argc, char **argv)
{
    if (argc != 2) {
        kshell_print(tty, "usage: mkdir DIR\n");
        return;
    }
    char path[KSHELL_PATH_MAX];
    if (!resolve(tty, "mkdir", argv[1], path))
        return;
    if (mkdir(path, 0777) != 0)
        kshell_print(tty, "mkdir: %s: %s\n", path, strerror(errno));
}

void kshell_cmd_rm(tty_t *tty, int argc, char **argv)
{
    if (argc != 2) {
        kshell_print(tty, "usage: rm FILE\n");
        return;
    }
    char path[KSHELL_PATH_MAX];
    if (!resolve(tty, "rm", argv[1], path))
        return;
    if (is_directory(path)) {
        kshell_print(tty, "rm: %s: is a directory (use rmdir)\n", path);
        return;
    }
    if (unlink(path) != 0)
        kshell_print(tty, "rm: %s: %s\n", path, strerror(errno));
}

// True if the directory at path has no entries. FAT's "." and ".." are
// not returned by the VFS.
static bool is_empty_directory(const char *path)
{
    DIR *dir = opendir(path);
    if (dir == NULL)
        return false;
    bool empty = readdir(dir) == NULL;
    closedir(dir);
    return empty;
}

void kshell_cmd_rmdir(tty_t *tty, int argc, char **argv)
{
    if (argc != 2) {
        kshell_print(tty, "usage: rmdir DIR\n");
        return;
    }
    char path[KSHELL_PATH_MAX];
    if (!resolve(tty, "rmdir", argv[1], path))
        return;
    if (strcmp(path, "/") == 0 || !is_directory(path)) {
        kshell_print(tty, "rmdir: %s: not a directory\n", path);
        return;
    }
    // The FAT driver reports a non-empty directory as "permission denied".
    if (!is_empty_directory(path)) {
        kshell_print(tty, "rmdir: %s: directory not empty\n", path);
        return;
    }
    if (rmdir(path) != 0)
        kshell_print(tty, "rmdir: %s: %s\n", path, strerror(errno));
}

// Read one line typed on the TTY into buf (at most size - 1 characters),
// with echo and Backspace. kshell runs the TTY in raw mode, so commands that
// ask for input read it themselves. An LF right after a CR is skipped, so a
// terminal sending CR LF does not give an extra empty line.
static void read_line(tty_t *tty, char *buf, size_t size)
{
    static bool after_cr;
    size_t len = 0;
    for (;;) {
        char c;
        tty_read(tty, &c, 1, portMAX_DELAY);
        if (c == '\n' && after_cr) {
            after_cr = false;
            continue;
        }
        after_cr = (c == '\r');
        if (c == '\r' || c == '\n')
            break;
        if (c == '\b' || c == 0x7f) {
            if (len > 0) {
                len--;
                tty_write(tty, "\b \b", 3);
            }
            continue;
        }
        if ((c < ' ' || c > '~') && c != '\t')
            continue;
        if (len < size - 1) {
            buf[len++] = c;
            tty_write(tty, &c, 1);
        }
    }
    buf[len] = '\0';
    tty_write(tty, "\n", 1);
}

void kshell_cmd_write(tty_t *tty, int argc, char **argv)
{
    if (argc != 2) {
        kshell_print(tty, "usage: write FILE\n");
        return;
    }
    char path[KSHELL_PATH_MAX];
    if (!resolve(tty, "write", argv[1], path))
        return;
    if (is_directory(path)) {
        kshell_print(tty, "write: %s: is a directory\n", path);
        return;
    }
    FILE *f = fopen(path, "w");
    if (f == NULL) {
        kshell_print(tty, "write: %s: %s\n", path, strerror(errno));
        return;
    }
    kshell_print(tty, "Type the lines of %s; an empty line ends.\n", path);
    static char line[KSHELL_LINE_MAX + 1];   // static: keeps the task stack small
    for (;;) {
        read_line(tty, line, sizeof line);
        if (line[0] == '\0')
            break;
        if (fputs(line, f) == EOF || fputc('\n', f) == EOF) {
            kshell_print(tty, "write: %s: %s\n", path, strerror(errno));
            break;
        }
    }
    if (fclose(f) != 0)
        kshell_print(tty, "write: %s: %s\n", path, strerror(errno));
}

static void print_mounts(tty_t *tty)
{
    fs_mount_t mounts[FS_MOUNT_MAX];
    size_t count = fs_mounts(mounts, FS_MOUNT_MAX);
    if (count == 0) {
        kshell_print(tty, "nothing mounted\n");
        return;
    }
    kshell_print(tty, "Path  Slot  Type        Size  Mode\n");
    for (size_t i = 0; i < count; i++) {
        const fs_mount_t *m = &mounts[i];
        char slot[4] = "-";
        if (m->slot != 0 && m->slot != FS_SLOT_NONE)
            snprintf(slot, sizeof slot, "%u", m->slot);
        // /rom is often under 1 MiB: show it in KiB (rounded up) rather than 0.
        unsigned long size = (unsigned long)(m->size >> 20);
        const char *unit = "MiB";
        if (size == 0) {
            size = (unsigned long)((m->size + 1023) >> 10);
            unit = "KiB";
        }
        kshell_print(tty, "%-4s  %-4s  %-5s  %5lu %s  %s\n", m->path, slot, m->type, size, unit,
                     m->read_only ? "read-only" : "read-write");
    }
}

// Tell the user why fs_mount_sd failed.
static void print_mount_error(tty_t *tty, const char *cmd, esp_err_t err)
{
    switch (err) {
    case ESP_ERR_NOT_FOUND:
        kshell_print(tty, "%s: no card in the slot\n", cmd);
        break;
    case ESP_ERR_NOT_SUPPORTED:
        kshell_print(tty, "%s: no FAT partition on the card (format it?)\n", cmd);
        break;
    default:
        kshell_print(tty, "%s: mounting failed: %s (see the debug console)\n", cmd,
                     esp_err_to_name(err));
        break;
    }
}

void kshell_cmd_mount(tty_t *tty, int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        kshell_print(tty, "usage: mount\n");
        return;
    }
    esp_err_t err = fs_mount_sd();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE)   // INVALID_STATE: already mounted
        print_mount_error(tty, "mount", err);
    print_mounts(tty);
}

void kshell_cmd_eject(tty_t *tty, int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        kshell_print(tty, "usage: eject\n");
        return;
    }
    fs_unmount_sd();
    if (!is_directory(cwd))
        strcpy(cwd, "/");
    kshell_print(tty, "The card can be removed.\n");
}

// Where the partition in slot is mounted, or NULL.
static const char *mount_path(const fs_mount_t *mounts, size_t count, uint8_t slot)
{
    for (size_t i = 0; i < count; i++)
        if (mounts[i].slot == slot)
            return mounts[i].path;
    return NULL;
}

void kshell_cmd_part(tty_t *tty, int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        kshell_print(tty, "usage: part\n");
        return;
    }
    fs_partition_t parts[FS_PARTITION_MAX];
    size_t count;
    esp_err_t err = fs_partitions(parts, &count);
    if (err == ESP_ERR_NOT_FOUND) {
        kshell_print(tty, "part: no card in the slot\n");
        return;
    }
    if (err == ESP_ERR_NOT_SUPPORTED) {
        kshell_print(tty, "part: no partition table (sector 0 has no 55 AA)\n");
        return;
    }
    if (err != ESP_OK) {
        kshell_print(tty, "part: reading the card failed: %s\n", esp_err_to_name(err));
        return;
    }
    if (count == 1 && parts[0].slot == 0)
        kshell_print(tty, "No MBR: the whole card is one volume.\n");

    fs_mount_t mounts[FS_MOUNT_MAX];
    size_t mounted = fs_mounts(mounts, FS_MOUNT_MAX);
    kshell_print(tty, "Slot  Type       Start    Sectors       Size  Status\n");
    for (size_t i = 0; i < count; i++) {
        const fs_partition_t *p = &parts[i];
        char slot[4] = "-";
        if (p->slot != 0)
            snprintf(slot, sizeof slot, "%u", p->slot);
        const char *status = p->skip;
        if (status == NULL) {
            status = mount_path(mounts, mounted, p->slot);
            if (status == NULL)
                status = "not mounted";
        }
        kshell_print(tty, "%-4s  %02X    %10lu %10lu  %5lu MiB  %s\n", slot, p->type,
                     (unsigned long)p->start, (unsigned long)p->count,
                     (unsigned long)(p->count / (1024 * 1024 / SD_SECTOR_SIZE)), status);
    }
}

// Ask a yes/no question; "y" or "yes" (any case) is yes, anything else no.
static bool ask_yes(tty_t *tty, const char *question)
{
    kshell_print(tty, "%s (y/N) ", question);
    char answer[5];   // room for "yes" plus one more, to tell "yess" apart
    read_line(tty, answer, sizeof answer);
    for (char *p = answer; *p != '\0'; p++)
        *p = (char)tolower((unsigned char)*p);
    return strcmp(answer, "y") == 0 || strcmp(answer, "yes") == 0;
}

void kshell_cmd_format(tty_t *tty, int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        kshell_print(tty, "usage: format\n");
        return;
    }
    // A mounted card is already started; restarting it under FatFs is not.
    if (!fs_sd_mounted()) {
        esp_err_t err = sd_start();
        if (err != ESP_OK) {
            print_mount_error(tty, "format", err);
            return;
        }
    }
    sd_info_t info;
    if (sd_info(&info) != ESP_OK) {
        kshell_print(tty, "format: no card info\n");
        return;
    }
    kshell_print(tty, "Card %s, %lu MiB. Everything on it will be lost.\n", info.name,
                 (unsigned long)(info.sector_count / (1024 * 1024 / SD_SECTOR_SIZE)));
    if (!ask_yes(tty, "Erase card?")) {
        kshell_print(tty, "Not formatted.\n");
        return;
    }

    kshell_print(tty, "Formatting...\n");
    esp_err_t err = fs_format_sd();
    if (!is_directory(cwd))
        strcpy(cwd, "/");
    if (err == ESP_ERR_INVALID_SIZE) {
        kshell_print(tty, "format: the card is too small for FAT32\n");
        return;
    }
    if (err != ESP_OK) {
        kshell_print(tty, "format: failed: %s (see the debug console)\n", esp_err_to_name(err));
        return;
    }
    err = fs_mount_sd();
    if (err != ESP_OK)
        print_mount_error(tty, "format", err);
    print_mounts(tty);
}
