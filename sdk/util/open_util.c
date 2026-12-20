// open_util.c: see open_util.h.
#include "open_util.h"

#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

extern char **environ;

static const char *const TEXT_EXT[] = {
    "txt", "c", "h", "lua", "conf", "ini", "menu", "sh", "shrc",
};

static bool has_ext(const char *name, const char *ext)
{
    const char *dot = strrchr(name, '.');
    return dot && strcasecmp(dot + 1, ext) == 0;
}

// ".fvb.gz": the image format, gzipped (imgview and pixed read it).
static bool has_fvb_gz_ext(const char *name)
{
    size_t len = strlen(name);
    return len >= 7 && strcasecmp(name + len - 7, ".fvb.gz") == 0;
}

// Z-code stories: .z1-.z8, .zblorb, .zlb (frotz's own list is zi_is_story, programs/wm/frotz).
static bool has_story_ext(const char *name)
{
    const char *dot = strrchr(name, '.');
    if (!dot || dot == name || (dot[1] != 'z' && dot[1] != 'Z'))
        return false;
    if (dot[2] >= '1' && dot[2] <= '8' && dot[3] == '\0')
        return true;
    return strcasecmp(dot + 1, "zblorb") == 0 || strcasecmp(dot + 1, "zlb") == 0;
}

static bool has_text_ext(const char *name)
{
    const char *dot = strrchr(name, '.');
    if (!dot)
        return false;
    for (size_t i = 0; i < sizeof TEXT_EXT / sizeof *TEXT_EXT; i++)
        if (strcasecmp(dot + 1, TEXT_EXT[i]) == 0)
            return true;
    return false;
}

open_opener open_with(const char *name, const unsigned char *head, size_t n, bool exec, bool gui)
{
    if (exec)
        return gui ? OPEN_SELF : OPEN_TERM;   // an executable ELF or #! script: a window program alone, else in a terminal
    if (has_ext(name, "fvb") || has_fvb_gz_ext(name) || has_ext(name, "png") || has_ext(name, "jpg") ||
        has_ext(name, "jpeg") || has_ext(name, "gif") || has_ext(name, "bmp"))
        return OPEN_IMGVIEW;   // editing an FVB is File > Edit in Pixel Editor, in the viewer
    if (has_ext(name, "md"))
        return OPEN_MDVIEW;
    if (has_ext(name, "wav") || has_ext(name, "mp3") || has_ext(name, "mod") || has_ext(name, "xm"))
        return OPEN_PLAYER;
    if (has_story_ext(name))
        return OPEN_FROTZ;
    if (has_ext(name, "ch8") || has_ext(name, "sc8") || has_ext(name, "xo8"))
        return OPEN_CHIP8;
    if (has_text_ext(name))
        return OPEN_NOTEPAD;
    if (n > 0 && memchr(head, '\0', n))
        return OPEN_HEXEDIT;
    return OPEN_NOTEPAD;
}

const char *open_prog(open_opener o)
{
    switch (o) {
    case OPEN_SELF:
        return NULL;
    case OPEN_TERM:
        return "/sys/wm/term";
    case OPEN_HEXEDIT:
        return "/sys/wm/hexedit";
    case OPEN_IMGVIEW:
        return "/sys/wm/imgview";
    case OPEN_MDVIEW:
        return "/sys/wm/mdview";
    case OPEN_PLAYER:
        return "/sys/wm/player";
    case OPEN_FROTZ:
        return "/sys/wm/frotz";
    case OPEN_CHIP8:
        return "/sys/wm/chip8";
    default:
        return "/sys/wm/notepad";
    }
}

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

bool open_is_gui(const char *path, const unsigned char *head, size_t n)
{
    if (is_elf(head, n))
        return elf_has_mark(path);
    if (n >= 2 && head[0] == '#' && head[1] == '!' && interpreter_is_gui(head, n))
        return true;
    return has_marker_line(head, n);
}

int open_file(const char *path, const char **prog)
{
    if (prog)
        *prog = NULL;
    unsigned char head[512];
    size_t n = 0;
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return errno;
    ssize_t r = read(fd, head, sizeof head);
    close(fd);
    if (r > 0)
        n = (size_t)r;
    struct stat st;
    bool exec = stat(path, &st) == 0 && S_ISREG(st.st_mode) && access(path, X_OK) == 0;
    const char *base = strrchr(path, '/');
    open_opener o = open_with(base ? base + 1 : path, head, n, exec, exec && open_is_gui(path, head, n));
    const char *p = o == OPEN_SELF ? path : open_prog(o);
    if (prog)
        *prog = p;
    char *argv[] = { (char *)p, (char *)path, NULL };
    if (o == OPEN_SELF)
        argv[1] = NULL;
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&at, 0);
    pid_t pid;
    int err = posix_spawn(&pid, p, NULL, &at, argv, environ);
    posix_spawnattr_destroy(&at);
    return err;
}
