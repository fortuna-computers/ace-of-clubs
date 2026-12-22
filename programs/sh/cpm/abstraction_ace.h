#ifndef ABSTRACT_H
#define ABSTRACT_H

#include <ctype.h>
#include <errno.h>
#include <dirent.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <poll.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

/* RunCPM's speed limiter (-m) needs a wall clock: here clock() is the process's CPU time. */
static unsigned long millis(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec * 1000UL + now.tv_nsec / 1000000L;
}

#define HostOS 0x02

/* This is RunCPM's abstraction_posix.h adapted to Ace of Clubs (task 14.26b):
   - every host path goes through _hostpath(), which maps the drive letter to a folder
     (cpm_drive_root, set up by cpm.c) instead of the current directory;
   - directory search uses opendir/readdir (the SDK has no glob);
   - drives marked read-only in cpm_ro_drives give CP/M's R/O error (see RW below);
   - the console is the program's own terminal (cpm.c puts it in raw mode). */
#define HOSTPATH_MAX 192
#define CPM_DRIVES 16

/* Host folder of each drive, NULL where the drive does not exist. Bit n of
   cpm_ro_drives set: drive n is read-only, whatever BDOS 13 does to roVector. */
extern const char *cpm_drive_root[CPM_DRIVES];
extern uint16 cpm_ro_drives;
/* Upstream tests the current drive; the file calls must test the FCB's drive (SAVE "B:X"
   from A>). Every use of RW in disk.h has the FCB in F. */
#define RW (((roVector) | cpm_ro_drives) & (1 << (F->dr ? F->dr - 1 : cDrive)))

/* Drive the running program was loaded from (set by _ccp_search): _ace_open in disk.h
   looks there for files missing on the default drive. */
uint8 ace_prog_drive = 0;

/* Externals for abstracted functions need to go here */
static FILE *_sys_fopen_r(uint8 *fname);
int _sys_fseek(FILE *file, long delta, int origin);
long _sys_ftell(FILE *file);
long _sys_fread(void *buffer, long size, long count, FILE *file);
int _sys_fflush(FILE *file);
int _sys_fclose(FILE *file);

/* Memory abstraction functions */
/*===============================================================================*/
static uint16 _RamLoad(uint8 *fname, uint16 address, uint16 maxsize) {
    long l;
    FILE *file = _sys_fopen_r(fname);
    _sys_fseek(file, 0, SEEK_END);
    l = _sys_ftell(file);
    if (maxsize && l > maxsize)
        l = maxsize;
    _sys_fseek(file, 0, SEEK_SET);
    _sys_fread(_RamSysAddr(address), 1, l, file); // (todo) This can overwrite past RAM space

    _sys_fclose(file);
    return (uint16)l;
}

/* Filesystem (disk) abstraction functions */
/*===============================================================================*/
#define FOLDERCHAR '/'
#define FILEBASE "./"   /* only the length matters: findNextDirName keeps upstream's "./A/0/NAME" form */

/* Host path of a CP/M name ("A", "A/0", "A/0/NAME.EXT": drive letter first, then the
   part below the drive's folder). A drive with no folder gives a path that fails with
   ENOTDIR, so CP/M reports it as not selectable. */
static void _hostpath(char *out, const uint8 *fname) {
    int d = toupper(fname[0]) - 'A';
    const char *root = (d >= 0 && d < CPM_DRIVES) ? cpm_drive_root[d] : NULL;
    if (root == NULL)
        root = "/dev/null/nodrive";
    snprintf(out, HOSTPATH_MAX, "%s%s", root, (const char *)fname + 1);
}

/* truncate() by path is missing from the SDK */
static int _truncate_path(const char *path, long length) {
    int fd = open(path, O_WRONLY);
    if (fd < 0)
        return -1;
    int r = ftruncate(fd, length);
    close(fd);
    return r;
}

typedef struct {
    uint8 dr;
    uint8 fn[8];
    uint8 tp[3];
    uint8 ex, s1, s2, rc;
    uint8 al[16];
    uint8 cr, r0, r1, r2;
} CPM_FCB;

typedef struct {
    uint8 dr;
    uint8 fn[8];
    uint8 tp[3];
    uint8 ex, s1, s2, rc;
    uint8 al[16];
} CPM_DIRENTRY;

static uint8 _sys_exists(uint8 *fname) {
    char fullpath[HOSTPATH_MAX];
    _hostpath(fullpath, fname);
    return (!access((const char *)fullpath, F_OK));
}

static FILE *_sys_fopen_r(uint8 *fname) {
    char fullpath[HOSTPATH_MAX];
    _hostpath(fullpath, fname);
    return (fopen((const char *)fullpath, "rb"));
}

static FILE *_sys_fopen_w(uint8 *fname) {
    char fullpath[HOSTPATH_MAX];
    _hostpath(fullpath, fname);
    return (fopen((const char *)fullpath, "wb"));
}

static FILE *_sys_fopen_rw(uint8 *fname) {
    char fullpath[HOSTPATH_MAX];
    _hostpath(fullpath, fname);
    return (fopen((const char *)fullpath, "r+b"));
}

static FILE *_sys_fopen_a(uint8 *fname) {
    char fullpath[HOSTPATH_MAX];
    _hostpath(fullpath, fname);
    return (fopen((const char *)fullpath, "a"));
}

int _sys_fseek(FILE *file, long delta, int origin) {
    return (fseek(file, delta, origin));
}

long _sys_ftell(FILE *file) {
    return (ftell(file));
}

long _sys_fread(void *buffer, long size, long count, FILE *file) {
    return (fread(buffer, size, count, file));
}

static long _sys_fwrite(const void *buffer, long size, long count, FILE *file) {
    return (fwrite(buffer, size, count, file));
}

static int _sys_fputc(int ch, FILE *file) {
    return (fputc(ch, file));
}

__attribute__((unused)) static int _sys_feof(FILE *file) {
    return (feof(file));
}

int _sys_fflush(FILE *file) {
    return (fflush(file));
}

int _sys_fclose(FILE *file) {
    return (fclose(file));
}

static int _sys_remove(uint8 *fname) {
    char fullpath[HOSTPATH_MAX];
    _hostpath(fullpath, fname);
    return (remove((const char *)fullpath));
}

static int _sys_rename(uint8 *name1, uint8 *name2) {
    char fullpath1[HOSTPATH_MAX];
    _hostpath(fullpath1, name1);
    char fullpath2[HOSTPATH_MAX];
    _hostpath(fullpath2, name2);
    return (rename((const char *)fullpath1, (const char *)fullpath2));
}

static int _sys_select(uint8 *disk) {
    struct stat st;
    char fullpath[HOSTPATH_MAX];
    _hostpath(fullpath, disk);
    return ((stat((char *)fullpath, &st) == 0) && S_ISDIR(st.st_mode));
}

static long _sys_filesize(uint8 *fname) {
    long l = -1;
    FILE *file = _sys_fopen_r(fname);
    if (file != NULL) {
        _sys_fseek(file, 0, SEEK_END);
        l = _sys_ftell(file);
        _sys_fclose(file);
    }
    return (l);
}

static int _sys_openfile(uint8 *fname) {
    FILE *file = _sys_fopen_r(fname);
    if (file != NULL)
        _sys_fclose(file);
    return (file != NULL);
}

#ifdef CPM3
// Returns the host file modification time (seconds since the Unix epoch), or 0 if not found
unsigned long _sys_filemtime(uint8 *filename) {
    struct stat st;
    char fullpath[HOSTPATH_MAX];
    _hostpath(fullpath, filename);
    if (stat((char *)fullpath, &st) == 0)
        return ((unsigned long)st.st_mtime);
    return (0);
}

// Returns 1 if the host file is read-only (no write permission), 0 otherwise
uint8 _sys_isreadonly(uint8 *filename) {
    char fullpath[HOSTPATH_MAX];
    _hostpath(fullpath, filename);
    return (access((char *)fullpath, W_OK) != 0 ? 1 : 0);
}

// Truncates the host file to 'length' bytes. Returns 0 on success.
int _sys_truncate(uint8 *filename, long length) {
    char fullpath[HOSTPATH_MAX];
    _hostpath(fullpath, filename);
    return (_truncate_path(fullpath, length));
}
#endif

static int _sys_makefile(uint8 *fname) {
    FILE *file = _sys_fopen_a(fname);
    if (file != NULL)
        _sys_fclose(file);
    return (file != NULL);
}

static int _sys_deletefile(uint8 *fname) {
    return (!_sys_remove(fname));
}

static int _sys_renamefile(uint8 *fname, uint8 *nname) {
    return (!_sys_rename(&fname[0], &nname[0]));
}

#ifdef DEBUGLOG
void _sys_logbuffer(uint8 *buffer) {
    FILE *file;
    #ifdef CONSOLELOG
    puts((char *)buffer);
    #else
    uint8 s = 0;
    while (*(buffer + s)) // Computes buffer size
        ++s;
    file = _sys_fopen_a((uint8 *)LogName);
    _sys_fwrite(buffer, 1, s, file);
    _sys_fclose(file);
    #endif
}
#endif

static uint8 _sys_readseq(uint8 *fname, long fpos) {
    uint8 result = 0xff;
    uint8 bytesread;
    uint8 dmabuf[128];
    uint8 i;

    FILE *file = _sys_fopen_r(&fname[0]);
    if (file != NULL) {
        if (!_sys_fseek(file, fpos, 0)) {
            for (i = 0; i < 128; ++i)
                dmabuf[i] = 0x1a;
            bytesread = (uint8)_sys_fread(&dmabuf[0], 1, 128, file);
            if (bytesread) {
                for (i = 0; i < 128; ++i)
                    _RamWrite(dmaAddr + i, dmabuf[i]);
            }
            result = bytesread ? 0x00 : 0x01;
        } else {
            result = 0x01;
        }
        _sys_fclose(file);
    } else {
        result = 0x10;
    }

    return (result);
}

static uint8 _sys_writeseq(uint8 *fname, long fpos) {
    uint8 result = 0xff;

    FILE *file = _sys_fopen_rw(&fname[0]);
    if (file != NULL) {
        if (!_sys_fseek(file, fpos, 0)) {
            if (_sys_fwrite(_RamSysAddr(dmaAddr), 1, 128, file))
                result = 0x00;
        } else {
            result = 0x01;
        }
        _sys_fclose(file);
    } else {
        result = 0x10;
    }

    return (result);
}

static uint8 _sys_readrand(uint8 *fname, long fpos) {
    uint8 result = 0xff;
    uint8 bytesread;
    uint8 dmabuf[128];
    uint8 i;
    long extSize;

    FILE *file = _sys_fopen_r(&fname[0]);
    if (file != NULL) {
        if (!_sys_fseek(file, fpos, 0)) {
            for (i = 0; i < 128; ++i)
                dmabuf[i] = 0x1a;
            bytesread = (uint8)_sys_fread(&dmabuf[0], 1, 128, file);
            if (bytesread) {
                for (i = 0; i < 128; ++i)
                    _RamWrite(dmaAddr + i, dmabuf[i]);
            }
            result = bytesread ? 0x00 : 0x01;
        } else {
            if (fpos >= 65536L * 128) {
                result = 0x06; // seek past 8MB (largest file size in CP/M)
            } else {
                _sys_fseek(file, 0, SEEK_END);
                extSize = _sys_ftell(file);
                // round file size up to next full logical extent
                extSize = 16384 * ((extSize / 16384) + ((extSize % 16384) ? 1 : 0));
                if (fpos < extSize)
                    result = 0x01; // reading unwritten data
                else
                    result = 0x04; // seek to unwritten extent
            }
        }
        _sys_fclose(file);
    } else {
        result = 0x10;
    }

    return (result);
}

static uint8 _sys_writerand(uint8 *fname, long fpos) {
    uint8 result = 0xff;

    FILE *file = _sys_fopen_rw(&fname[0]);
    if (file != NULL) {
        if (!_sys_fseek(file, fpos, 0)) {
            if (_sys_fwrite(_RamSysAddr(dmaAddr), 1, 128, file))
                result = 0x00;
        } else {
            result = 0x06;
        }
        _sys_fclose(file);
    } else {
        result = 0x10;
    }

    return (result);
}

static uint8 _Truncate(char *fn, uint8 rc) {
    uint8 result = 0x00;
    char fullpath[HOSTPATH_MAX];
    _hostpath(fullpath, fn);
    if (_truncate_path(fullpath, rc * 128))
        result = 0xff;
    return (result);
}

static void _MakeUserDir(void) {
    uint8 dFolder = cDrive + 'A';
    uint8 uFolder = toupper(tohex(userCode));

    uint8 path[4] = {dFolder, FOLDERCHAR, uFolder, 0};
    char fullpath[HOSTPATH_MAX];
    _hostpath(fullpath, path);

    mkdir((char *)fullpath, S_IRUSR | S_IWUSR | S_IXUSR);
}

static uint8 _sys_makedisk(uint8 drive) {
    uint8 result = 0;
    if (drive < 1 || drive > 16) {
        result = 0xff;
    } else {
        uint8 dFolder = drive + '@';
        uint8 disk[2] = {dFolder, 0};
        char fullpath1[HOSTPATH_MAX];
        _hostpath(fullpath1, disk);
        if (mkdir((char *)fullpath1, S_IRUSR | S_IWUSR | S_IXUSR)) {
            result = 0xfe;
        } else {
            uint8 path[4] = {dFolder, FOLDERCHAR, '0', 0};
            char fullpath2[HOSTPATH_MAX];
            _hostpath(fullpath2, path);
            mkdir((char *)fullpath2, S_IRUSR | S_IWUSR | S_IXUSR);
        }
    }

    return (result);
}

int dirPos;

/* Directory listing for the search: the names "A/U/NAME.EXT" of drive A (user U, or every
   user), sorted like glob() did. Only names that fit a CP/M name (8.3) are kept. */
#define FIND_MAX 512
static char findList[FIND_MAX][HOSTPATH_MAX < 24 ? HOSTPATH_MAX : 24];

static int _findcmp(const void *a, const void *b) {
    return strcmp((const char *)a, (const char *)b);
}

static int _findlist(char drive, char user) {
    static const char users[] = "0123456789ABCDEFGHIJKLMNOPQRSTUV";
    int n = 0;
    for (const char *u = users; *u; ++u) {
        if (user != '?' && *u != user)
            continue;
        char dirrel[4] = {drive, FOLDERCHAR, *u, 0}, host[HOSTPATH_MAX];
        _hostpath(host, (uint8 *)dirrel);
        DIR *d = opendir(host);
        if (d == NULL)
            continue;
        struct dirent *e;
        while ((e = readdir(d)) != NULL && n < FIND_MAX) {
            if (e->d_name[0] == '.' || strlen(e->d_name) > 12)
                continue;
            snprintf(findList[n++], sizeof(findList[0]), "%c%c%c%c%s", drive, FOLDERCHAR, *u, FOLDERCHAR, e->d_name);
        }
        closedir(d);
    }
    qsort(findList, n, sizeof(findList[0]), _findcmp);
    return n;
}

static char findNextDirName[128];
static uint16 fileRecords = 0;
static uint16 fileExtents = 0;
static uint16 fileExtentsUsed = 0;
static uint16 firstFreeAllocBlock;

static uint8 _findnext(uint8 isdir) {
    uint8 result = 0xff;
    char dir[6] = {'?', FOLDERCHAR, 0, FOLDERCHAR, '*', 0};
    int i;
    struct stat st;
    uint32 bytes;

    if (allExtents && fileRecords) {
        // _SearchFirst was called with '?' in the FCB's EX field, so
        // we need to return all file extents.
        // The last found file was large enough that in CP/M it would
        // have another directory entry, so mock up the next entry
        // for the file.
        _mockupDirEntry(1);
        result = 0;
    } else {
        // Either we're only interested in the first directory entry
        // for each file, or the previously found file has had the
        // required number of dierctory entries returned already.
        dir[0] = filename[0];
        if (allUsers)
            dir[2] = '?';
        else
            dir[2] = filename[2];
        {
            int count = _findlist(dir[0], dir[2]);
            for (i = dirPos; i < count; ++i) {
                ++dirPos;
                snprintf(findNextDirName, sizeof(findNextDirName), "%s%s", FILEBASE, findList[i]);
                char *shortName = &findNextDirName[strlen(FILEBASE)];
                char statpath[HOSTPATH_MAX];
                _hostpath(statpath, (uint8 *)shortName);
                _HostnameToFCBname((uint8 *)shortName, fcbname);
                if (match(fcbname, pattern) &&
                    (stat(statpath, &st) == 0) &&
                    S_ISREG(st.st_mode) &&
                    isxdigit((uint8)shortName[2]) &&
                    (isupper((uint8)shortName[2]) || isdigit((uint8)shortName[2]))) {
                    if (allUsers)
                        currFindUser = isdigit((uint8)shortName[2]) ? shortName[2] - '0' : shortName[2] - 'A' + 10;
                    if (isdir) {
                        // account for host files that aren't multiples of the block size
                        // by rounding their bytes up to the next multiple of blocks
                        bytes = st.st_size;
                        if (bytes & (BlkSZ - 1))
                            bytes = (bytes & ~(BlkSZ - 1)) + BlkSZ;
                        // calculate the number of 128 byte records and 16K
                        // extents for this file. _mockupDirEntry will use
                        // these values to populate the returned directory
                        // entry, and decrement the # of records and extents
                        // left to process in the file.
                        fileRecords = bytes / BlkSZ;
                        fileExtents = fileRecords / BlkEX + ((fileRecords & (BlkEX - 1)) ? 1 : 0);
                        fileExtentsUsed = 0;
                        firstFreeAllocBlock = firstBlockAfterDir;
                        _mockupDirEntry(1);
                    } else {
                        fileRecords = 0;
                        fileExtents = 0;
                        fileExtentsUsed = 0;
                        firstFreeAllocBlock = firstBlockAfterDir;
                    }
                    _RamWrite(tmpFCB, filename[0] - '@');
                    _HostnameToFCB(tmpFCB, (uint8 *)shortName);
                    result = 0x00;
                    break;
                }
            }
        }
    }
    return (result);
}

static uint8 _findfirst(uint8 isdir) {
    dirPos = 0; // Set directory search to start from the first position
    _HostnameToFCBname(filename, pattern);
    fileRecords = 0;
    fileExtents = 0;
    fileExtentsUsed = 0;
    return (_findnext(isdir));
}

static uint8 _findnextallusers(uint8 isdir) {
    return _findnext(isdir);
}

static uint8 _findfirstallusers(uint8 isdir) {
    dirPos = 0;
    strcpy((char *)pattern, "???????????");
    fileRecords = 0;
    fileExtents = 0;
    fileExtentsUsed = 0;
    return (_findnextallusers(isdir));
}

/* Hardware abstraction functions */
/*===============================================================================*/
static void _HardwareInit(void) {
}

static void _HardwareOut(const uint32 Port, const uint32 Value) {
    (void)Port;
    (void)Value;
}

static uint32 _HardwareIn(const uint32 Port) {
    (void)Port;
    return 0;
}

/* Console abstraction functions */
/*===============================================================================*/

static struct termios _old_term;
static int _term_saved = 0;

/* Raw mode: keys reach CP/M at once and unchanged (^C, ^S, ^Q included: WordStar and
   Turbo Pascal use them), Enter is CR. cpm.c restores the terminal on its own exits
   and on SIGINT/SIGTERM through _console_reset. */
static void _console_init(void) {
    struct termios t;
    if (tcgetattr(STDIN_FILENO, &_old_term) != 0)
        return; /* not a terminal: leave the input as it is */
    _term_saved = 1;
    t = _old_term;
    t.c_lflag &= ~(ICANON | ECHO | ISIG);
    t.c_iflag &= ~ICRNL;
    t.c_cc[VMIN] = 1;
    t.c_cc[VTIME] = 0;
    tcsetattr(STDIN_FILENO, TCSANOW, &t);
    setvbuf(stdin, (char *)NULL, _IONBF, 0);
    setvbuf(stdout, (char *)NULL, _IOFBF, 1024);
}

static void _console_reset(void) {
    fflush(stdout);
    if (_term_saved) {
        tcsetattr(STDIN_FILENO, TCSANOW, &_old_term);
        _term_saved = 0;
    }
}

/* Ctrl-] leaves at once, whatever CP/M is doing (^C is CP/M's: it breaks programs and
   reboots the CCP, so it cannot be the way out). It is seen whenever the program looks
   at the keyboard, which is every program that waits for a key or tests for one. */
#define KEY_LEAVE 0x1d
static long _last_poll_ms = 0;

/* Bytes of the last keypress not yet given to CP/M: one key can be several. */
#define KEY_BYTES 16
static uint8 _queue[KEY_BYTES];
static int _queue_len = 0, _queue_pos = 0;

/* CP/M programs know no ANSI sequences: the arrows and editing keys become WordStar's control
   keys. The ESC O forms are the terminal's application cursor mode; serial terminals send
   ESC [1~ and ESC [4~ for Home and End. */
static const struct {
    const char *seq; /* what follows ESC */
    const char *keys;
} _key_map[] = {
    { "[A", "\005" }, { "OA", "\005" },               /* Up: ^E */
    { "[B", "\030" }, { "OB", "\030" },               /* Down: ^X */
    { "[D", "\023" }, { "OD", "\023" },               /* Left: ^S */
    { "[C", "\004" }, { "OC", "\004" },               /* Right: ^D */
    { "[2~", "\026" },                               /* Insert: ^V */
    { "[3~", "\007" },                               /* Del: ^G */
    { "[H", "\021\023" }, { "OH", "\021\023" }, { "[1~", "\021\023" }, /* Home: ^Q S */
    { "[F", "\021\004" }, { "OF", "\021\004" }, { "[4~", "\021\004" }, /* End: ^Q D */
    { "[1;5D", "\001" },                             /* Ctrl+Left: ^A */
    { "[1;5C", "\006" },                             /* Ctrl+Right: ^F */
    { "[1;5H", "\021\022" },                          /* Ctrl+Home: ^Q R */
    { "[1;5F", "\021\003" },                          /* Ctrl+End: ^Q C */
};

static void _leave_now(void) {
    _console_reset();
    exit(0);
}

/* The terminal sends DEL (0x7F) for Backspace. CP/M's console erases on screen only for ^H
   (0x08); programs such as MBASIC treat 0x7F as "rubout" and echo the deleted character. */
static int _key(int c) {
    return c == 0x7F ? 0x08 : c;
}

/* An Esc read while collecting the sequence before it. Not ungetc: poll() would not see it. */
static int _held = -1;

/* The next byte from the terminal, waiting up to `ms` (-1: for ever); -1 when none came. */
static int _read_byte(int ms) {
    if (_held >= 0) {
        int held = _held;
        _held = -1;
        return held;
    }
    struct pollfd pfd = { .fd = STDIN_FILENO, .events = POLLIN };
    if (ms >= 0 && (poll(&pfd, 1, ms) != 1 || !(pfd.revents & POLLIN)))
        return -1;
    int c = getchar();
    if (c == EOF || c == KEY_LEAVE) /* EOF: the terminal went away */
        _leave_now();
    return c;
}

/* How long the rest of an escape sequence may take before the Esc counts as a key itself. */
#define ESC_WAIT_MS 50

/* Queue the keypress that starts with byte `c`: the CP/M keys of a sequence in _key_map,
   anything else unchanged. */
static void _queue_key(int c) {
    char seq[KEY_BYTES];
    int n = 0;
    seq[n++] = (char)_key(c);
    while (seq[0] == 0x1b && n < KEY_BYTES - 1) {
        int next = _read_byte(ESC_WAIT_MS);
        if (next < 0)
            break;
        if (next == 0x1b) { /* another key already: translate it on its own */
            _held = next;
            break;
        }
        seq[n++] = (char)next;
        if (n == 2 && next != '[' && next != 'O')
            break; /* Esc then a plain key */
        if (n > 2 && (seq[1] == 'O' || (next >= 0x40 && next <= 0x7E)))
            break; /* the sequence's last byte */
    }
    seq[n] = '\0';
    const char *keys = seq;
    for (size_t i = 0; seq[0] == 0x1b && i < sizeof _key_map / sizeof _key_map[0]; i++) {
        if (strcmp(seq + 1, _key_map[i].seq) == 0) {
            keys = _key_map[i].keys;
            n = (int)strlen(keys);
            break;
        }
    }
    memcpy(_queue, keys, n);
    _queue_len = n;
    _queue_pos = 0;
}

static int _kbhit(void) {
    if (_queue_pos < _queue_len)
        return 1;
    /* MBASIC and friends ask once per statement; a poll() system call each time slows the
       emulation to a crawl, so look at the keyboard at most every 10 ms. */
    long ms = (long)millis();
    if (ms - _last_poll_ms < 10)
        return 0;
    _last_poll_ms = ms;
    fflush(stdout); /* the program is about to look at the keyboard: show what it printed */
    int c = _read_byte(0);
    if (c < 0)
        return 0;
    _queue_key(c);
    return 1;
}

static uint8 _getch(void) {
    if (_queue_pos >= _queue_len) {
        fflush(stdout);
        _queue_key(_read_byte(-1));
    }
    return _queue[_queue_pos++];
}

/* Ace of Clubs: the console's bytes 0x80-0xFF are IBM PC code page 437 (18.8.5), the terminal
   takes UTF-8. */
static const uint16_t cp437_high[128] = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7,
    0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
    0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9,
    0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192,
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA,
    0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556,
    0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F,
    0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B,
    0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4,
    0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,
    0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248,
    0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0,
};

/* CP/M's LF only goes down a line, but the tty writes every '\n' as CR LF. A LF that does not
   follow a CR (Sargon draws its squares with LF and backspaces) goes as ESC D, VT100's index. */
static uint8 _last_out = 0;

static void _putch(uint8 ch) {
    if (ch == '\n' && _last_out != '\r') {
        fputs("\033D", stdout);
    } else if (ch < 0x80) {
        putchar(ch);
    } else {
        unsigned u = cp437_high[ch - 0x80];
        if (u < 0x800) {
            putchar(0xC0 | (u >> 6));
        } else {
            putchar(0xE0 | (u >> 12));
            putchar(0x80 | ((u >> 6) & 0x3F));
        }
        putchar(0x80 | (u & 0x3F));
    }
    _last_out = ch;
    if (ch == '\n')
        fflush(stdout);
}

static uint8 _getche(void) {
    uint8 ch = _getch();

    /* The echo is the typed byte as it is: a UTF-8 key comes back whole, not as CP437. */
    putchar(ch);
    if (ch == '\n')
        fflush(stdout);

    return ch;
}

static void _clrscr(void) {
    fputs("\033[H\033[2J", stdout);
}

#endif
