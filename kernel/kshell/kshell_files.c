// kshell's file commands: ls, cat, catb, cd, pwd, mkdir, rm, rmdir, cp, mv,
// write, mount, eject, part, format.
// Files are reached through the VFS with plain libc calls; the fs module
// only mounts and formats the card.
#include "kshell_files.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "fs.h"
#include "kshell_con.h"
#include "kshell_format.h"
#include "kshell_line.h"
#include "path.h"
#include "drivers/sd.h"

// kshell's current directory, its own (kshell is not a process).
static char cwd[PATH_SIZE] = "/";

const char *kshell_cwd(void)
{
    return cwd;
}

static void set_cwd(const char *path)
{
    strcpy(cwd, path);
}

// Resolve a command's path argument (NULL: the current directory) into
// out, or print why it can't be.
static bool resolve(const char *cmd, const char *arg, char *out)
{
    if (path_resolve(cwd, arg != NULL ? arg : "", out, PATH_SIZE))
        return true;
    kshell_print("%s: path too long (at most %d characters)\n", cmd, PATH_SIZE - 1);
    return false;
}

static bool is_directory(const char *path)
{
    DIR *dir = opendir(path);
    if (dir == NULL)
        return false;
    closedir(dir);
    return true;
}

// One ls line: date, size (or <DIR>), name.
static void print_entry(const char *name, const struct stat *st)
{
    struct tm tm;
    localtime_r(&st->st_mtime, &tm);
    char when[20] = "";
    // FAT dates start in 1980; an all-zero date (no clock when the file
    // was written) comes out earlier and is shown blank.
    if (tm.tm_year >= 80)
        strftime(when, sizeof when, "%Y-%m-%d %H:%M", &tm);
    if (S_ISDIR(st->st_mode))
        kshell_print("%-16s  %10s  %s\n", when, "<DIR>", name);
    else
        kshell_print("%-16s  %10llu  %s\n", when, (unsigned long long)st->st_size, name);
}

// dir/name into out; false if it does not fit. The root is "/", not "".
static bool join(char out[PATH_SIZE], const char *dir, const char *name)
{
    const char *sep = strcmp(dir, "/") == 0 ? "" : "/";
    return snprintf(out, PATH_SIZE, "%s%s%s", dir, sep, name) < PATH_SIZE;
}

void kshell_cmd_ls(int argc, char **argv)
{
    if (argc > 2) {
        kshell_print("usage: ls [PATH]\n");
        return;
    }
    char path[PATH_SIZE];
    if (!resolve("ls", argc == 2 ? argv[1] : NULL, path))
        return;

    DIR *dir = opendir(path);
    if (dir == NULL) {
        struct stat st;
        if (stat(path, &st) != 0) {
            kshell_print("ls: %s: %s\n", path, strerror(errno));
            return;
        }
        print_entry(path, &st);
        return;
    }
    struct dirent *entry;
    while (!kshell_interrupted() && (entry = readdir(dir)) != NULL) {
        char full[PATH_SIZE];
        struct stat st;
        if (!join(full, path, entry->d_name) || stat(full, &st) != 0) {
            kshell_print("%16s  %10s  %s\n", "", "?", entry->d_name);
            continue;
        }
        print_entry(entry->d_name, &st);
    }
    closedir(dir);
}

// Open the file named by a cat/catb argument, or print why not.
static FILE *open_file(const char *cmd, const char *arg)
{
    char path[PATH_SIZE];
    if (!resolve(cmd, arg, path))
        return NULL;
    if (is_directory(path)) {
        kshell_print("%s: %s: is a directory\n", cmd, path);
        return NULL;
    }
    FILE *f = fopen(path, "rb");
    if (f == NULL)
        kshell_print("%s: %s: %s\n", cmd, path, strerror(errno));
    return f;
}

void kshell_cmd_cat(int argc, char **argv)
{
    if (argc != 2) {
        kshell_print("usage: cat FILE\n");
        return;
    }
    FILE *f = open_file("cat", argv[1]);
    if (f == NULL)
        return;
    static char buf[512];   // static: keeps the task stack small
    size_t n;
    while (!kshell_interrupted() && (n = fread(buf, 1, sizeof buf, f)) > 0)
        kshell_write(buf, n);
    if (ferror(f))
        kshell_print("\ncat: read error: %s\n", strerror(errno));
    fclose(f);
}

void kshell_cmd_catb(int argc, char **argv)
{
    if (argc != 2) {
        kshell_print("usage: catb FILE\n");
        return;
    }
    FILE *f = open_file("catb", argv[1]);
    if (f == NULL)
        return;
    // The address column is the offset in the file.
    uint8_t bytes[KSHELL_HEXDUMP_BYTES];
    uint32_t offset = 0;
    size_t n;
    while (!kshell_interrupted() && (n = fread(bytes, 1, sizeof bytes, f)) > 0) {
        char line[KSHELL_HEXDUMP_LINE];
        size_t len = kshell_hexdump_line(line, offset, bytes, n);
        line[len++] = '\n';
        kshell_write(line, len);
        offset += (uint32_t)n;
    }
    if (ferror(f))
        kshell_print("catb: read error: %s\n", strerror(errno));
    fclose(f);
}

void kshell_cmd_cd(int argc, char **argv)
{
    if (argc > 2) {
        kshell_print("usage: cd [DIR]\n");
        return;
    }
    char path[PATH_SIZE];
    if (!resolve("cd", argc == 2 ? argv[1] : "/", path))
        return;
    if (!is_directory(path)) {
        kshell_print("cd: %s: not a directory\n", path);
        return;
    }
    set_cwd(path);
}

void kshell_cmd_pwd(int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        kshell_print("usage: pwd\n");
        return;
    }
    kshell_print("%s\n", cwd);
}

void kshell_cmd_mkdir(int argc, char **argv)
{
    if (argc != 2) {
        kshell_print("usage: mkdir DIR\n");
        return;
    }
    char path[PATH_SIZE];
    if (!resolve("mkdir", argv[1], path))
        return;
    if (mkdir(path, 0777) != 0)
        kshell_print("mkdir: %s: %s\n", path, strerror(errno));
}

void kshell_cmd_rm(int argc, char **argv)
{
    if (argc != 2) {
        kshell_print("usage: rm FILE\n");
        return;
    }
    char path[PATH_SIZE];
    if (!resolve("rm", argv[1], path))
        return;
    if (is_directory(path)) {
        kshell_print("rm: %s: is a directory (use rmdir)\n", path);
        return;
    }
    if (unlink(path) != 0)
        kshell_print("rm: %s: %s\n", path, strerror(errno));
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

void kshell_cmd_rmdir(int argc, char **argv)
{
    if (argc != 2) {
        kshell_print("usage: rmdir DIR\n");
        return;
    }
    char path[PATH_SIZE];
    if (!resolve("rmdir", argv[1], path))
        return;
    if (strcmp(path, "/") == 0 || !is_directory(path)) {
        kshell_print("rmdir: %s: not a directory\n", path);
        return;
    }
    // The FAT driver reports a non-empty directory as "permission denied".
    if (!is_empty_directory(path)) {
        kshell_print("rmdir: %s: directory not empty\n", path);
        return;
    }
    if (rmdir(path) != 0)
        kshell_print("rmdir: %s: %s\n", path, strerror(errno));
}

static bool ask_yes(const char *question);

// Whether cp/mv may write to the target path: true if it doesn't exist, or
// it is a file and the user agrees to replace it.
static bool may_write_target(const char *cmd, const char *target)
{
    struct stat st;
    if (stat(target, &st) != 0)
        return true;
    if (S_ISDIR(st.st_mode)) {
        kshell_print("%s: %s: is a directory\n", cmd, target);
        return false;
    }
    char question[PATH_SIZE + 16];
    snprintf(question, sizeof question, "Replace %s?", target);
    return ask_yes(question);
}

// Resolve the FILE and NEWFILE arguments of cp; false (after printing
// why) if either is too long or both name the same file. FAT ignores case,
// so a.txt and A.TXT are one file (ASCII case only is checked here).
static bool resolve_pair(char **argv, char *source, char *target)
{
    if (!resolve(argv[0], argv[1], source) || !resolve(argv[0], argv[2], target))
        return false;
    if (strcasecmp(source, target) == 0) {
        kshell_print("%s: %s: source and target are the same\n", argv[0], source);
        return false;
    }
    return true;
}

// Copy source to target (both open); false on a read or write error, with
// errno set.
static bool copy_data(FILE *from, FILE *to)
{
    static char buf[512];   // static: keeps the task stack small
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, from)) > 0)
        if (fwrite(buf, 1, n, to) != n)
            return false;
    return !ferror(from);
}

void kshell_cmd_cp(int argc, char **argv)
{
    if (argc != 3) {
        kshell_print("usage: cp FILE NEWFILE\n");
        return;
    }
    char source[PATH_SIZE], target[PATH_SIZE];
    if (!resolve_pair(argv, source, target))
        return;
    FILE *from = open_file("cp", argv[1]);
    if (from == NULL)
        return;
    if (!may_write_target("cp", target)) {
        fclose(from);
        return;
    }
    FILE *to = fopen(target, "wb");
    if (to == NULL) {
        kshell_print("cp: %s: %s\n", target, strerror(errno));
        fclose(from);
        return;
    }
    bool ok = copy_data(from, to);
    int copy_errno = errno;
    fclose(from);
    if (fclose(to) != 0 && ok) {
        ok = false;
        copy_errno = errno;
    }
    if (!ok) {
        // No half copies: a failed copy (a full card, say) leaves no target.
        kshell_print("cp: %s: %s; partial copy removed\n", target, strerror(copy_errno));
        unlink(target);
    }
}

void kshell_cmd_mv(int argc, char **argv)
{
    if (argc != 3) {
        kshell_print("usage: mv PATH NEWPATH\n");
        return;
    }
    char source[PATH_SIZE], target[PATH_SIZE];
    if (!resolve("mv", argv[1], source) || !resolve("mv", argv[2], target))
        return;
    // A change of case only (a.txt to A.txt) is a rename of the same file.
    bool case_only = strcasecmp(source, target) == 0;
    if (case_only && strcmp(source, target) == 0) {
        kshell_print("mv: %s: source and target are the same\n", source);
        return;
    }
    struct stat st;
    if (stat(source, &st) != 0) {
        kshell_print("mv: %s: %s\n", source, strerror(errno));
        return;
    }
    if (!case_only && !may_write_target("mv", target))
        return;
    if (rename(source, target) == 0)
        return;
    // FAT's rename never replaces a file: remove the old one (the user
    // agreed) and try again. Other errors are checked first, so a move
    // that can't work never loses the target.
    if (errno == EEXIST && !case_only && unlink(target) == 0 && rename(source, target) == 0)
        return;
    if (errno == EXDEV)
        kshell_print("mv: %s and %s are on different volumes (use cp, then rm)\n", source,
                     target);
    else
        kshell_print("mv: %s: %s\n", source, strerror(errno));
}

// Read one typed line into buf (at most size - 1 characters), with echo
// and Backspace. An LF right after a CR is skipped, so a
// terminal sending CR LF does not give an extra empty line.
static void read_line(char *buf, size_t size)
{
    static bool after_cr;
    size_t len = 0;
    for (;;) {
        char c = (char)kshell_getc();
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
                kshell_write("\b \b", 3);
            }
            continue;
        }
        if ((c < ' ' || c > '~') && c != '\t')
            continue;
        if (len < size - 1) {
            buf[len++] = c;
            kshell_write(&c, 1);
        }
    }
    buf[len] = '\0';
    kshell_write("\n", 1);
}

void kshell_cmd_write(int argc, char **argv)
{
    if (argc != 2) {
        kshell_print("usage: write FILE\n");
        return;
    }
    char path[PATH_SIZE];
    if (!resolve("write", argv[1], path))
        return;
    if (is_directory(path)) {
        kshell_print("write: %s: is a directory\n", path);
        return;
    }
    FILE *f = fopen(path, "w");
    if (f == NULL) {
        kshell_print("write: %s: %s\n", path, strerror(errno));
        return;
    }
    kshell_print("Type the lines of %s; an empty line ends.\n", path);
    static char line[KSHELL_LINE_MAX + 1];   // static: keeps the task stack small
    for (;;) {
        read_line(line, sizeof line);
        if (line[0] == '\0')
            break;
        if (fputs(line, f) == EOF || fputc('\n', f) == EOF) {
            kshell_print("write: %s: %s\n", path, strerror(errno));
            break;
        }
    }
    if (fclose(f) != 0)
        kshell_print("write: %s: %s\n", path, strerror(errno));
}

// A byte count as "%5lu MiB"; under 1 MiB (/bin often is, and a full
// card's free space) in KiB, rounded up, rather than 0 MiB.
static void format_size(char *out, size_t size, uint64_t bytes)
{
    unsigned long n = (unsigned long)(bytes >> 20);
    const char *unit = "MiB";
    if (n == 0) {
        n = (unsigned long)((bytes + 1023) >> 10);
        unit = "KiB";
    }
    snprintf(out, size, "%5lu %s", n, unit);
}

static void print_mounts(void)
{
    fs_mount_t mounts[FS_MOUNT_MAX];
    size_t count = fs_mounts(mounts, FS_MOUNT_MAX);
    if (count == 0) {
        kshell_print("nothing mounted\n");
        return;
    }
    kshell_print("Path  Slot  Type        Size        Free  Mode\n");
    for (size_t i = 0; i < count; i++) {
        const fs_mount_t *m = &mounts[i];
        char slot[4] = "-";
        if (m->slot != 0 && m->slot != FS_SLOT_NONE)
            snprintf(slot, sizeof slot, "%u", m->slot);
        char size[12], free_space[12];
        format_size(size, sizeof size, m->size);
        format_size(free_space, sizeof free_space, m->free);
        kshell_print("%-4s  %-4s  %-5s  %s  %s  %s\n", m->path, slot, m->type, size,
                     free_space, m->read_only ? "read-only" : "read-write");
    }
}

// Tell the user why fs_mount_sd failed.
static void print_mount_error(const char *cmd, esp_err_t err)
{
    switch (err) {
    case ESP_ERR_NOT_FOUND:
        kshell_print("%s: no card in the slot\n", cmd);
        break;
    case ESP_ERR_NOT_SUPPORTED:
        kshell_print("%s: no FAT partition on the card (format it?)\n", cmd);
        break;
    default:
        kshell_print("%s: mounting failed: %s (see the debug console)\n", cmd,
                     esp_err_to_name(err));
        break;
    }
}

void kshell_cmd_mount(int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        kshell_print("usage: mount\n");
        return;
    }
    esp_err_t err = fs_mount_sd();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE)   // INVALID_STATE: already mounted
        print_mount_error("mount", err);
    print_mounts();
}

void kshell_cmd_eject(int argc, char **argv)
{
    bool force = argc == 2 && strcmp(argv[1], "-f") == 0;
    if (argc > 2 || (argc == 2 && !force)) {
        kshell_print("usage: eject [-f]\n");
        return;
    }
    if (fs_unmount_sd(force) != ESP_OK) {
        int open = fs_sd_open_files();
        if (open > 0)
            kshell_print("eject: %d files open on the card; eject -f closes them\n", open);
        else
            kshell_print("eject: can't tell whether files are open (see the debug "
                              "console); eject -f closes them\n");
        return;
    }
    if (!is_directory(cwd))
        set_cwd("/");
    kshell_print("The card can be removed.\n");
}

// Where the partition in slot is mounted, or NULL.
static const char *mount_path(const fs_mount_t *mounts, size_t count, uint8_t slot)
{
    for (size_t i = 0; i < count; i++)
        if (mounts[i].slot == slot)
            return mounts[i].path;
    return NULL;
}

void kshell_cmd_part(int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        kshell_print("usage: part\n");
        return;
    }
    fs_partition_t parts[FS_PARTITION_MAX];
    size_t count;
    esp_err_t err = fs_partitions(parts, &count);
    if (err == ESP_ERR_NOT_FOUND) {
        kshell_print("part: no card in the slot\n");
        return;
    }
    if (err == ESP_ERR_NOT_SUPPORTED) {
        kshell_print("part: no partition table (sector 0 has no 55 AA)\n");
        return;
    }
    if (err != ESP_OK) {
        kshell_print("part: reading the card failed: %s\n", esp_err_to_name(err));
        return;
    }
    if (count == 1 && parts[0].slot == 0)
        kshell_print("No MBR: the whole card is one volume.\n");

    fs_mount_t mounts[FS_MOUNT_MAX];
    size_t mounted = fs_mounts(mounts, FS_MOUNT_MAX);
    kshell_print("Slot  Type       Start    Sectors       Size  Status\n");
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
        kshell_print("%-4s  %02X    %10lu %10lu  %5lu MiB  %s\n", slot, p->type,
                     (unsigned long)p->start, (unsigned long)p->count,
                     (unsigned long)(p->count / (1024 * 1024 / SD_SECTOR_SIZE)), status);
    }
}

// Ask a yes/no question; "y" or "yes" (any case) is yes, anything else no.
static bool ask_yes(const char *question)
{
    kshell_print("%s (y/N) ", question);
    char answer[5];   // room for "yes" plus one more, to tell "yess" apart
    read_line(answer, sizeof answer);
    for (char *p = answer; *p != '\0'; p++)
        *p = (char)tolower((unsigned char)*p);
    return strcmp(answer, "y") == 0 || strcmp(answer, "yes") == 0;
}

void kshell_cmd_format(int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        kshell_print("usage: format\n");
        return;
    }
    // A mounted card is already started; restarting it under FatFs is not.
    if (!fs_sd_mounted()) {
        esp_err_t err = sd_start();
        if (err != ESP_OK) {
            print_mount_error("format", err);
            return;
        }
    }
    sd_info_t info;
    if (sd_info(&info) != ESP_OK) {
        kshell_print("format: no card info\n");
        return;
    }
    kshell_print("Card %s, %lu MiB. Everything on it will be lost.\n", info.name,
                 (unsigned long)(info.sector_count / (1024 * 1024 / SD_SECTOR_SIZE)));
    if (!ask_yes("Erase card?")) {
        kshell_print("Not formatted.\n");
        return;
    }

    kshell_print("Formatting...\n");
    esp_err_t err = fs_format_sd();
    if (!is_directory(cwd))
        set_cwd("/");
    if (err == ESP_ERR_INVALID_SIZE) {
        kshell_print("format: the card is too small for FAT32\n");
        return;
    }
    if (err != ESP_OK) {
        kshell_print("format: failed: %s (see the debug console)\n", esp_err_to_name(err));
        return;
    }
    err = fs_mount_sd();
    if (err != ESP_OK)
        print_mount_error("format", err);
    print_mounts();
}
