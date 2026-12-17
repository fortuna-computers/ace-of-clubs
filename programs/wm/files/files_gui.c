// files_gui.c: see files_gui.h.
#include "files_gui.h"

#include <fcntl.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

// The little-endian ELF32 fields this file needs (read by offset, so there are no struct layouts to trust).
#define EH_SHOFF 32
#define EH_SHENTSIZE 46
#define EH_SHNUM 48
#define EH_SHSTRNDX 50
#define EH_SIZE 52
#define SH_NAME 0
#define SH_OFFSET 16
#define SH_SIZE 20
#define SH_MIN 40

static const char MARK[] = ".ace.gui";

static uint32_t le32(const unsigned char *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint16_t le16(const unsigned char *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}

static bool read_at(int fd, void *buf, size_t n, uint32_t off)
{
    return lseek(fd, (off_t)off, SEEK_SET) >= 0 && read(fd, buf, n) == (ssize_t)n;
}

static bool is_elf(const unsigned char *head, size_t n)
{
    return n >= 4 && memcmp(head, "\x7f" "ELF", 4) == 0;
}

// Step 1: look for the section in the ELF file at `path`.
static bool elf_has_mark(const char *path)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return false;
    bool found = false;
    unsigned char eh[EH_SIZE], sh[SH_MIN];
    if (!read_at(fd, eh, sizeof eh, 0) || !is_elf(eh, sizeof eh) || eh[4] != 1 /* 32-bit */ || eh[5] != 1 /* LE */)
        goto done;
    uint32_t shoff = le32(eh + EH_SHOFF);
    uint16_t entsize = le16(eh + EH_SHENTSIZE), num = le16(eh + EH_SHNUM), strndx = le16(eh + EH_SHSTRNDX);
    if (entsize < SH_MIN || strndx >= num)
        goto done;
    if (!read_at(fd, sh, sizeof sh, shoff + (uint32_t)strndx * entsize))
        goto done;
    uint32_t stroff = le32(sh + SH_OFFSET), strsize = le32(sh + SH_SIZE);
    for (uint16_t i = 0; i < num && !found; i++) {
        if (!read_at(fd, sh, sizeof sh, shoff + (uint32_t)i * entsize))
            break;
        uint32_t name = le32(sh + SH_NAME);
        char buf[sizeof MARK];
        if (name >= strsize || strsize - name < sizeof MARK)
            continue;   // the name (with its NUL) would run past the string table
        if (read_at(fd, buf, sizeof buf, stroff + name) && memcmp(buf, MARK, sizeof MARK) == 0)
            found = true;
    }
done:
    close(fd);
    return found;
}

// Step 2: "#!interp ..." whose interpreter is a marked ELF.
static bool interpreter_is_gui(const unsigned char *head, size_t n)
{
    char interp[256];
    size_t i = 2, len = 0;
    while (i < n && head[i] != ' ' && head[i] != '\t' && head[i] != '\n' && head[i] != '\r' && len < sizeof interp - 1)
        interp[len++] = (char)head[i++];
    interp[len] = '\0';
    if (len == 0 || len == sizeof interp - 1)   // none, or too long to be a path
        return false;
    int fd = open(interp, O_RDONLY);
    if (fd < 0)
        return false;
    unsigned char magic[4];
    ssize_t r = read(fd, magic, sizeof magic);
    close(fd);
    return r == 4 && is_elf(magic, 4) && elf_has_mark(interp);
}

// Step 3: a marker line in the first bytes.
static bool has_marker_line(const unsigned char *head, size_t n)
{
    size_t i = 0;
    while (i < n) {
        size_t e = i;
        while (e < n && head[e] != '\n')
            e++;
        size_t next = e + 1;
        size_t b = i;
        while (b < e && (head[b] == ' ' || head[b] == '\t'))
            b++;
        while (e > b && (head[e - 1] == ' ' || head[e - 1] == '\t' || head[e - 1] == '\r'))
            e--;
        size_t len = e - b;
        if ((len == 11 && memcmp(head + b, "-- ace: gui", 11) == 0) ||
            (len == 10 && memcmp(head + b, "# ace: gui", 10) == 0))
            return true;
        i = next;
    }
    return false;
}

bool fg_is_gui(const char *path, const unsigned char *head, size_t n)
{
    if (is_elf(head, n))
        return elf_has_mark(path);
    if (n >= 2 && head[0] == '#' && head[1] == '!' && interpreter_is_gui(head, n))
        return true;
    return has_marker_line(head, n);
}
