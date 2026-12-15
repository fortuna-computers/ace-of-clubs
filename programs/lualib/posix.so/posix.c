// posix: the standard (POSIX) system calls that Lua's own library lacks:
// file descriptors, directories, stat, processes, the terminal, the clock.
// What io/os already do (files as streams, remove, rename, getenv, time,
// execute) is left to them. Errors come back as nil, message, errno, as in
// io.open. A file descriptor is a "posix.fd" userdata, closed when collected
// or by <close>; a plain integer is accepted wherever an fd is taken (so 0, 1
// and 2 are usable and never closed behind the caller's back).
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <mqueue.h>
#include <poll.h>
#include <pty.h>
#include <signal.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "lauxlib.h"
#include "lua.h"

#define FD_TYPE "posix.fd"
#define READ_CHUNK 4096   // largest single read; bigger requests get less (as read(2))
#define SPAWN_ARGS_MAX 64

typedef struct {
    int fd;   // -1 once closed
} lfd_t;

// nil, "what: strerror", errno: the failure triple io.open returns.
static int fail(lua_State *L, const char *what)
{
    int err = errno;
    lua_pushnil(L);
    if (what != NULL)
        lua_pushfstring(L, "%s: %s", what, strerror(err));
    else
        lua_pushstring(L, strerror(err));
    lua_pushinteger(L, err);
    return 3;
}

// true on success (result 0), the failure triple otherwise.
static int result(lua_State *L, int r, const char *what)
{
    if (r == -1)
        return fail(L, what);
    lua_pushboolean(L, 1);
    return 1;
}

// --- file descriptors

static int push_fd(lua_State *L, int fd)
{
    lfd_t *f = lua_newuserdatauv(L, sizeof *f, 0);
    f->fd = fd;
    luaL_setmetatable(L, FD_TYPE);
    return 1;
}

// The fd at index i: a posix.fd (open) or an integer.
static int check_fd(lua_State *L, int i)
{
    if (lua_isinteger(L, i))
        return (int)lua_tointeger(L, i);
    lfd_t *f = luaL_checkudata(L, i, FD_TYPE);
    if (f->fd < 0)
        luaL_argerror(L, i, "fd is closed");
    return f->fd;
}

static const struct { const char *mode; int flags; } open_modes[] = {
    { "r",  O_RDONLY },
    { "r+", O_RDWR },
    { "w",  O_WRONLY | O_CREAT | O_TRUNC },
    { "w+", O_RDWR | O_CREAT | O_TRUNC },
    { "a",  O_WRONLY | O_CREAT | O_APPEND },
    { "a+", O_RDWR | O_CREAT | O_APPEND },
};

// open(path [, mode]): mode as io.open's ("r" default; "b" ignored).
static int l_open(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    const char *mode = luaL_optstring(L, 2, "r");
    char clean[3] = "";
    size_t n = 0;
    for (const char *c = mode; *c != '\0'; c++)
        if (*c != 'b' && n < sizeof clean - 1)
            clean[n++] = *c;
    clean[n] = '\0';
    for (size_t i = 0; i < sizeof open_modes / sizeof open_modes[0]; i++) {
        if (strcmp(clean, open_modes[i].mode) == 0) {
            int fd = open(path, open_modes[i].flags, 0666);
            return fd == -1 ? fail(L, path) : push_fd(L, fd);
        }
    }
    return luaL_argerror(L, 2, lua_pushfstring(L, "invalid mode '%s'", mode));
}

static int fd_close(lua_State *L)
{
    lfd_t *f = luaL_checkudata(L, 1, FD_TYPE);
    if (f->fd < 0)
        return luaL_error(L, "fd is already closed");
    int fd = f->fd;
    f->fd = -1;
    return result(L, close(fd), NULL);
}

// close(fd): a posix.fd (as fd:close()) or a plain integer, which the
// caller owns (a pcm fd from ace.pcm_open).
static int l_close(lua_State *L)
{
    if (lua_isinteger(L, 1))
        return result(L, close((int)lua_tointeger(L, 1)), NULL);
    return fd_close(L);
}

// __gc and __close: close quietly if still open.
static int fd_collect(lua_State *L)
{
    lfd_t *f = luaL_checkudata(L, 1, FD_TYPE);
    if (f->fd >= 0)
        close(f->fd);
    f->fd = -1;
    return 0;
}

static int fd_tostring(lua_State *L)
{
    lfd_t *f = luaL_checkudata(L, 1, FD_TYPE);
    if (f->fd < 0)
        lua_pushliteral(L, "posix.fd (closed)");
    else
        lua_pushfstring(L, "posix.fd (%d)", f->fd);
    return 1;
}

static int fd_fileno(lua_State *L)
{
    lua_pushinteger(L, check_fd(L, 1));
    return 1;
}

// read(fd [, n]): up to n bytes (default and at most READ_CHUNK); "" at end
// of file.
static int l_read(lua_State *L)
{
    int fd = check_fd(L, 1);
    lua_Integer want = luaL_optinteger(L, 2, READ_CHUNK);
    luaL_argcheck(L, want >= 0, 2, "negative count");
    if (want > READ_CHUNK)
        want = READ_CHUNK;
    luaL_Buffer b;
    char *p = luaL_buffinitsize(L, &b, (size_t)want);
    ssize_t got = read(fd, p, (size_t)want);
    if (got == -1)
        return fail(L, NULL);
    luaL_pushresultsize(&b, (size_t)got);
    return 1;
}

// write(fd, s): the number of bytes written.
static int l_write(lua_State *L)
{
    int fd = check_fd(L, 1);
    size_t len;
    const char *s = luaL_checklstring(L, 2, &len);
    ssize_t put = write(fd, s, len);
    if (put == -1)
        return fail(L, NULL);
    lua_pushinteger(L, put);
    return 1;
}

// seek(fd [, whence [, offset]]): as io's file:seek; the new position.
static int l_seek(lua_State *L)
{
    static const char *const names[] = { "set", "cur", "end", NULL };
    static const int whences[] = { SEEK_SET, SEEK_CUR, SEEK_END };
    int fd = check_fd(L, 1);
    int w = luaL_checkoption(L, 2, "cur", names);
    lua_Integer offset = luaL_optinteger(L, 3, 0);
    off_t pos = lseek(fd, (off_t)offset, whences[w]);
    if (pos == -1)
        return fail(L, NULL);
    lua_pushinteger(L, pos);
    return 1;
}

static int l_truncate(lua_State *L)
{
    int fd = check_fd(L, 1);
    return result(L, ftruncate(fd, (off_t)luaL_checkinteger(L, 2)), NULL);
}

static int l_isatty(lua_State *L)
{
    lua_pushboolean(L, isatty(check_fd(L, 1)));
    return 1;
}

// --- poll

#define POLL_MAX 64   // the kernel's limit per call

static const struct { const char *name; short bit; } poll_events[] = {
    { "IN", POLLIN }, { "PRI", POLLPRI }, { "OUT", POLLOUT },
    { "ERR", POLLERR }, { "HUP", POLLHUP }, { "NVAL", POLLNVAL },
};
#define POLL_EVENTS (sizeof poll_events / sizeof poll_events[0])

// The events table at index i ({ IN = true, OUT = true }) as poll bits.
static short check_events(lua_State *L, int i)
{
    short bits = 0;
    if (lua_isnil(L, i))
        return 0;
    luaL_checktype(L, i, LUA_TTABLE);
    for (size_t k = 0; k < POLL_EVENTS; k++) {
        if (lua_getfield(L, i, poll_events[k].name) != LUA_TNIL && lua_toboolean(L, -1))
            bits |= poll_events[k].bit;
        lua_pop(L, 1);
    }
    return bits;
}

static void push_events(lua_State *L, short bits)
{
    lua_createtable(L, 0, 2);
    for (size_t k = 0; k < POLL_EVENTS; k++) {
        if (bits & poll_events[k].bit) {
            lua_pushboolean(L, 1);
            lua_setfield(L, -2, poll_events[k].name);
        }
    }
}

// poll(fds [, timeout]): wait until one of the fds is ready, as in
// luaposix: fds is { [fd] = { events = { IN = true, OUT = true } }, ... }
// (an fd is a posix.fd or an integer), and each entry gets a revents table
// ({ IN = true }, { HUP = true }...). timeout is in seconds, like sleep's
// (nil: no limit; 0: just look). Returns how many fds are ready (0: timed
// out), or nil, message, errno.
static int l_poll(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    int timeout = -1;
    if (!lua_isnoneornil(L, 2)) {
        lua_Number s = luaL_checknumber(L, 2);
        luaL_argcheck(L, s >= 0, 2, "negative time");
        timeout = s * 1000 >= 2e9 ? 2000000000 : (int)(s * 1000 + 0.999);
    }
    struct pollfd fds[POLL_MAX];
    nfds_t n = 0;
    lua_pushnil(L);
    while (lua_next(L, 1) != 0) {   // key at -2, entry at -1
        luaL_argcheck(L, n < POLL_MAX, 1, "more than 64 fds");
        luaL_argcheck(L, lua_istable(L, -1), 1, "each entry must be a table");
        lua_getfield(L, -1, "events");
        fds[n] = (struct pollfd){ .fd = check_fd(L, -3), .events = check_events(L, -1) };
        n++;
        lua_pop(L, 2);
    }
    int ready = poll(fds, n, timeout);
    if (ready == -1)
        return fail(L, NULL);
    // The same walk again: the table is unchanged, so the order is too.
    nfds_t i = 0;
    lua_pushnil(L);
    while (lua_next(L, 1) != 0) {
        push_events(L, fds[i++].revents);
        lua_setfield(L, -2, "revents");
        lua_pop(L, 1);
    }
    lua_pushinteger(L, ready);
    return 1;
}

// pipe(): read end, write end.
static int l_pipe(lua_State *L)
{
    int fds[2];
    if (pipe(fds) == -1)
        return fail(L, NULL);
    push_fd(L, fds[0]);
    push_fd(L, fds[1]);
    return 2;
}

// nonblock(fd [, on]): the O_NONBLOCK state after the call; with `on` sets
// or clears it first, keeping the other flags.
static int l_nonblock(lua_State *L)
{
    int fd = check_fd(L, 1);
    int flags = fcntl(fd, F_GETFL);
    if (flags == -1)
        return fail(L, NULL);
    if (!lua_isnoneornil(L, 2)) {
        luaL_checktype(L, 2, LUA_TBOOLEAN);
        int want = lua_toboolean(L, 2) ? flags | O_NONBLOCK : flags & ~O_NONBLOCK;
        if (want != flags && fcntl(fd, F_SETFL, want) == -1)
            return fail(L, NULL);
        flags = want;
    }
    lua_pushboolean(L, (flags & O_NONBLOCK) != 0);
    return 1;
}

// dup(fd): a new posix.fd on the same open file (lowest free number).
static int l_dup(lua_State *L)
{
    int fd = dup(check_fd(L, 1));
    return fd == -1 ? fail(L, NULL) : push_fd(L, fd);
}

// dup2(fd, n): makes integer n a copy of fd. n stays the caller's to manage.
static int l_dup2(lua_State *L)
{
    int fd = check_fd(L, 1);
    int n = (int)luaL_checkinteger(L, 2);
    return result(L, dup2(fd, n) == -1 ? -1 : 0, NULL);
}

// fsync(fd): flush a file to the card.
static int l_fsync(lua_State *L)
{
    return result(L, fsync(check_fd(L, 1)), NULL);
}

// openpty([rows, cols]): master, slave.
static int l_openpty(lua_State *L)
{
    struct winsize ws = { 0 };
    struct winsize *wsp = NULL;
    if (!lua_isnoneornil(L, 1) || !lua_isnoneornil(L, 2)) {
        lua_Integer rows = luaL_checkinteger(L, 1);
        lua_Integer cols = luaL_checkinteger(L, 2);
        luaL_argcheck(L, rows >= 1 && rows <= 65535, 1, "rows out of range");
        luaL_argcheck(L, cols >= 1 && cols <= 65535, 2, "columns out of range");
        ws.ws_row = (unsigned short)rows;
        ws.ws_col = (unsigned short)cols;
        wsp = &ws;
    }
    int m, s;
    if (openpty(&m, &s, NULL, NULL, wsp) == -1)
        return fail(L, NULL);
    push_fd(L, m);
    push_fd(L, s);
    return 2;
}

// getentropy(n): n random bytes, n at most 256.
static int l_getentropy(lua_State *L)
{
    lua_Integer n = luaL_checkinteger(L, 1);
    luaL_argcheck(L, n >= 0, 1, "negative length");
    char buf[256];
    if (n > (lua_Integer)sizeof buf) {
        errno = EINVAL;
        return fail(L, NULL);
    }
    if (getentropy(buf, (size_t)n) == -1)
        return fail(L, NULL);
    lua_pushlstring(L, buf, (size_t)n);
    return 1;
}

// --- message queues (<mqueue.h>): fds whose reads and writes are whole messages

// mq_open(name, flags [, maxmsg, msgsize]): a posix.fd on the queue. flags
// is letters: "r" receive, "w" send (both: "rw"), "c" create if missing,
// "x" fail if it exists, "n" don't wait (O_NONBLOCK). maxmsg and msgsize
// size a queue "c" creates (default 10 messages of 1024 bytes).
static int l_mq_open(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    const char *letters = luaL_checkstring(L, 2);
    bool r = false, w = false;
    int flags = 0;
    for (const char *c = letters; *c != '\0'; c++) {
        switch (*c) {
        case 'r': r = true; break;
        case 'w': w = true; break;
        case 'c': flags |= O_CREAT; break;
        case 'x': flags |= O_EXCL; break;
        case 'n': flags |= O_NONBLOCK; break;
        default: return luaL_argerror(L, 2, "letters are r, w, c, x, n");
        }
    }
    luaL_argcheck(L, r || w, 2, "needs r or w");
    flags |= r && w ? O_RDWR : w ? O_WRONLY : O_RDONLY;
    struct mq_attr attr = { .mq_maxmsg = 10, .mq_msgsize = 1024 };
    attr.mq_maxmsg = (long)luaL_optinteger(L, 3, attr.mq_maxmsg);
    attr.mq_msgsize = (long)luaL_optinteger(L, 4, attr.mq_msgsize);
    mqd_t q = mq_open(name, flags, 0666, &attr);
    if (q == -1)
        return fail(L, name);
    return push_fd(L, q);
}

// The longest timeout: ~31 years, far from overflowing the sums below.
#define TIMEOUT_MAX 1e9

// An absolute CLOCK_REALTIME time, the timeout in argument i (seconds,
// 0 to TIMEOUT_MAX) from now.
static struct timespec deadline(lua_State *L, int i)
{
    double secs = luaL_checknumber(L, i);
    luaL_argcheck(L, secs >= 0 && secs <= TIMEOUT_MAX, i, "timeout must be 0 to 1e9 seconds");
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    long long ns = (long long)t.tv_nsec + (long long)(secs * 1e9);
    t.tv_sec += (time_t)(ns / 1000000000LL);
    t.tv_nsec = (long)(ns % 1000000000LL);
    return t;
}

// mq_send(fd, s [, timeout]): true. Waits for room, or up to timeout
// seconds (then fails with ETIMEDOUT).
static int l_mq_send(lua_State *L)
{
    mqd_t q = check_fd(L, 1);
    size_t len;
    const char *s = luaL_checklstring(L, 2, &len);
    int r;
    if (lua_isnoneornil(L, 3)) {
        r = mq_send(q, s, len, 0);
    } else {
        struct timespec t = deadline(L, 3);
        r = mq_timedsend(q, s, len, 0, &t);
    }
    return result(L, r, NULL);
}

// mq_receive(fd [, timeout]): the oldest message, as a string. Waits for
// one, or up to timeout seconds (then fails with ETIMEDOUT).
static int l_mq_receive(lua_State *L)
{
    mqd_t q = check_fd(L, 1);
    bool timed = !lua_isnoneornil(L, 2);
    struct timespec t = timed ? deadline(L, 2) : (struct timespec){ 0 };
    struct mq_attr attr;
    if (mq_getattr(q, &attr) == -1)
        return fail(L, NULL);
    luaL_Buffer b;   // on the stack from here: arguments are read above
    char *p = luaL_buffinitsize(L, &b, (size_t)attr.mq_msgsize);
    ssize_t got = timed ? mq_timedreceive(q, p, (size_t)attr.mq_msgsize, NULL, &t)
                        : mq_receive(q, p, (size_t)attr.mq_msgsize, NULL);
    if (got == -1)
        return fail(L, NULL);
    luaL_pushresultsize(&b, (size_t)got);
    return 1;
}

// mq_getattr(fd): { maxmsg =, msgsize =, curmsgs =, nonblock = }.
static int l_mq_getattr(lua_State *L)
{
    struct mq_attr attr;
    if (mq_getattr(check_fd(L, 1), &attr) == -1)
        return fail(L, NULL);
    lua_createtable(L, 0, 4);
    lua_pushinteger(L, attr.mq_maxmsg);
    lua_setfield(L, -2, "maxmsg");
    lua_pushinteger(L, attr.mq_msgsize);
    lua_setfield(L, -2, "msgsize");
    lua_pushinteger(L, attr.mq_curmsgs);
    lua_setfield(L, -2, "curmsgs");
    lua_pushboolean(L, (attr.mq_flags & O_NONBLOCK) != 0);
    lua_setfield(L, -2, "nonblock");
    return 1;
}

// mq_unlink(name): true. Removes the name; holders keep the queue.
static int l_mq_unlink(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    return result(L, mq_unlink(name), name);
}

// --- files and directories

static const char *type_name(mode_t mode)
{
    if (S_ISREG(mode)) return "file";
    if (S_ISDIR(mode)) return "dir";
    if (S_ISCHR(mode)) return "char";
    if (S_ISFIFO(mode)) return "fifo";
    if (S_ISLNK(mode)) return "link";
    return "other";
}

static int push_stat(lua_State *L, const struct stat *st)
{
    lua_createtable(L, 0, 4);
    lua_pushstring(L, type_name(st->st_mode));
    lua_setfield(L, -2, "type");
    lua_pushinteger(L, st->st_size);
    lua_setfield(L, -2, "size");
    lua_pushinteger(L, st->st_mode & 07777);
    lua_setfield(L, -2, "mode");
    lua_pushinteger(L, st->st_mtime);
    lua_setfield(L, -2, "mtime");
    return 1;
}

static int l_stat(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    struct stat st;
    return stat(path, &st) == -1 ? fail(L, path) : push_stat(L, &st);
}

static int l_fstat(lua_State *L)
{
    struct stat st;
    return fstat(check_fd(L, 1), &st) == -1 ? fail(L, NULL) : push_stat(L, &st);
}

// dir([path]): the names in a directory ("." default), without "." and
// "..", in the order the file system gives them.
static int l_dir(lua_State *L)
{
    const char *path = luaL_optstring(L, 1, ".");
    DIR *d = opendir(path);
    if (d == NULL)
        return fail(L, path);
    lua_newtable(L);
    lua_Integer n = 0;
    struct dirent *e;
    errno = 0;
    while ((e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
            continue;
        lua_pushstring(L, e->d_name);
        lua_rawseti(L, -2, ++n);
    }
    int err = errno;
    closedir(d);
    if (err != 0) {
        errno = err;
        return fail(L, path);
    }
    return 1;
}

static int l_mkdir(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    return result(L, mkdir(path, 0777), path);
}

static int l_rmdir(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    return result(L, rmdir(path), path);
}

static int l_chdir(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    return result(L, chdir(path), path);
}

static int l_getcwd(lua_State *L)
{
    char buf[256];
    if (getcwd(buf, sizeof buf) == NULL)
        return fail(L, NULL);
    lua_pushstring(L, buf);
    return 1;
}

// access(path [, mode]): mode is any of "rwx" ("" or absent: exists).
static int l_access(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    const char *mode = luaL_optstring(L, 2, "");
    int how = 0;
    for (const char *c = mode; *c != '\0'; c++) {
        switch (*c) {
        case 'r': how |= R_OK; break;
        case 'w': how |= W_OK; break;
        case 'x': how |= X_OK; break;
        default: return luaL_argerror(L, 2, "mode must be made of 'r', 'w', 'x'");
        }
    }
    return result(L, access(path, how == 0 ? F_OK : how), path);
}

// utime(path [, mtime]): set the modification time (now by default). FAT
// keeps no access time, so both get the same value (newlib's headers lack
// UTIME_NOW/UTIME_OMIT for this target).
static int l_utime(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    time_t t = lua_isnoneornil(L, 2) ? time(NULL) : (time_t)luaL_checkinteger(L, 2);
    struct timespec times[2] = { { .tv_sec = t }, { .tv_sec = t } };
    return result(L, utimensat(AT_FDCWD, path, times, 0), path);
}

// --- processes

// opts[field] as an fd, or -1 when absent. Raises on a bad value, so it
// runs before anything that would need freeing.
static int opt_fd(lua_State *L, const char *field)
{
    int fd = -1;
    if (lua_getfield(L, 2, field) != LUA_TNIL) {
        fd = check_fd(L, -1);
        if (fd < 0)
            return luaL_error(L, "bad argument #2 (opts.%s = %d is not an fd)", field, fd);
    }
    lua_pop(L, 1);
    return fd;
}

// spawn(argv [, opts]) and spawnp: start argv[1] with arguments argv;
// opts.stdin, .stdout, .stderr (fds) and .pgroup (0: a new group). The pid.
// Every argument is checked before the spawn objects exist: a raised error
// cannot leak them.
static int do_spawn(lua_State *L, bool search)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    if (!lua_isnoneornil(L, 2))
        luaL_checktype(L, 2, LUA_TTABLE);
    lua_Integer argc = luaL_len(L, 1);
    luaL_argcheck(L, argc >= 1, 1, "argv is empty");
    luaL_argcheck(L, argc < SPAWN_ARGS_MAX, 1, "too many arguments");
    char *argv[SPAWN_ARGS_MAX];
    for (lua_Integer i = 1; i <= argc; i++) {
        // Strings only: a number would be converted to a new string that
        // nothing keeps alive once popped.
        if (lua_geti(L, 1, i) != LUA_TSTRING)
            return luaL_error(L, "bad argument #1 (argv[%d] is a %s, not a string)",
                              (int)i, luaL_typename(L, -1));
        argv[i - 1] = (char *)lua_tostring(L, -1);   // kept alive by the argv table
        lua_pop(L, 1);
    }
    argv[argc] = NULL;

    int fds[3] = { -1, -1, -1 };
    bool has_pgroup = false;
    pid_t pgroup = 0;
    if (lua_istable(L, 2)) {
        fds[0] = opt_fd(L, "stdin");
        fds[1] = opt_fd(L, "stdout");
        fds[2] = opt_fd(L, "stderr");
        if (lua_getfield(L, 2, "pgroup") != LUA_TNIL) {
            pgroup = (pid_t)luaL_checkinteger(L, -1);
            has_pgroup = true;
        }
        lua_pop(L, 1);
    }

    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attr;
    int err = posix_spawn_file_actions_init(&actions);
    if (err != 0) {
        errno = err;
        return fail(L, argv[0]);
    }
    err = posix_spawnattr_init(&attr);
    if (err == 0) {
        for (int target = 0; target < 3 && err == 0; target++)
            if (fds[target] >= 0 && fds[target] != target)
                err = posix_spawn_file_actions_adddup2(&actions, fds[target], target);
        if (err == 0 && has_pgroup) {
            err = posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP);
            if (err == 0)
                err = posix_spawnattr_setpgroup(&attr, pgroup);
        }
        pid_t pid = -1;
        if (err == 0)
            err = search ? posix_spawnp(&pid, argv[0], &actions, &attr, argv, NULL)
                         : posix_spawn(&pid, argv[0], &actions, &attr, argv, NULL);
        posix_spawnattr_destroy(&attr);
        if (err == 0) {
            posix_spawn_file_actions_destroy(&actions);
            lua_pushinteger(L, pid);
            return 1;
        }
    }
    posix_spawn_file_actions_destroy(&actions);
    errno = err;
    return fail(L, argv[0]);
}

static int l_spawn(lua_State *L) { return do_spawn(L, false); }
static int l_spawnp(lua_State *L) { return do_spawn(L, true); }

// wait([pid [, nohang]]): pid (-1 default: any child), exit code. With
// nohang and no child ended yet: 0.
static int l_wait(lua_State *L)
{
    pid_t pid = (pid_t)luaL_optinteger(L, 1, -1);
    int options = lua_toboolean(L, 2) ? WNOHANG : 0;
    int status = 0;
    pid_t got = waitpid(pid, &status, options);
    if (got == -1)
        return fail(L, NULL);
    lua_pushinteger(L, got);
    if (got == 0)
        return 1;
    lua_pushinteger(L, WEXITSTATUS(status));
    return 2;
}

// kill(pid [, sig]): SIGTERM by default; the target ends with 128 + sig.
static int l_kill(lua_State *L)
{
    pid_t pid = (pid_t)luaL_checkinteger(L, 1);
    int sig = (int)luaL_optinteger(L, 2, SIGTERM);
    return result(L, kill(pid, sig), NULL);
}

static int l_getpid(lua_State *L)
{
    lua_pushinteger(L, getpid());
    return 1;
}

static int l_setenv(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    const char *value = luaL_checkstring(L, 2);
    return result(L, setenv(name, value, 1), name);
}

static int l_unsetenv(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    return result(L, unsetenv(name), name);
}

// --- terminal

// The termios fields this system uses, by Lua name (Representation).
static const struct { const char *name; tcflag_t bit; bool lflag; } tty_flags[] = {
    { "icrnl",  ICRNL,  false },
    { "isig",   ISIG,   true },
    { "icanon", ICANON, true },
    { "echo",   ECHO,   true },
};
static const struct { const char *name; int index; } tty_chars[] = {
    { "vintr", VINTR }, { "verase", VERASE }, { "veof", VEOF },
    { "vtime", VTIME }, { "vmin", VMIN },
};
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

// tcgetattr(fd): { icrnl, isig, icanon, echo = booleans; vintr, verase,
// veof, vtime, vmin = integers }.
static int l_tcgetattr(lua_State *L)
{
    struct termios t;
    if (tcgetattr(check_fd(L, 1), &t) == -1)
        return fail(L, NULL);
    lua_createtable(L, 0, COUNT(tty_flags) + COUNT(tty_chars));
    for (size_t i = 0; i < COUNT(tty_flags); i++) {
        tcflag_t field = tty_flags[i].lflag ? t.c_lflag : t.c_iflag;
        lua_pushboolean(L, (field & tty_flags[i].bit) != 0);
        lua_setfield(L, -2, tty_flags[i].name);
    }
    for (size_t i = 0; i < COUNT(tty_chars); i++) {
        lua_pushinteger(L, t.c_cc[tty_chars[i].index]);
        lua_setfield(L, -2, tty_chars[i].name);
    }
    return 1;
}

// tcsetattr(fd, t [, when]): the fields present in t change, the others
// stay; when is "now" (default), "drain" or "flush".
static int l_tcsetattr(lua_State *L)
{
    static const char *const names[] = { "now", "drain", "flush", NULL };
    static const int actions[] = { TCSANOW, TCSADRAIN, TCSAFLUSH };
    int fd = check_fd(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    int when = luaL_checkoption(L, 3, "now", names);
    struct termios t;
    if (tcgetattr(fd, &t) == -1)
        return fail(L, NULL);
    for (size_t i = 0; i < COUNT(tty_flags); i++) {
        if (lua_getfield(L, 2, tty_flags[i].name) != LUA_TNIL) {
            tcflag_t *field = tty_flags[i].lflag ? &t.c_lflag : &t.c_iflag;
            if (lua_toboolean(L, -1))
                *field |= tty_flags[i].bit;
            else
                *field &= ~tty_flags[i].bit;
        }
        lua_pop(L, 1);
    }
    for (size_t i = 0; i < COUNT(tty_chars); i++) {
        if (lua_getfield(L, 2, tty_chars[i].name) != LUA_TNIL) {
            lua_Integer v = luaL_checkinteger(L, -1);
            luaL_argcheck(L, v >= 0 && v <= 255, 2, tty_chars[i].name);
            t.c_cc[tty_chars[i].index] = (cc_t)v;
        }
        lua_pop(L, 1);
    }
    return result(L, tcsetattr(fd, actions[when], &t), NULL);
}

static int l_tcgetpgrp(lua_State *L)
{
    pid_t pgid = tcgetpgrp(check_fd(L, 1));
    if (pgid == -1)
        return fail(L, NULL);
    lua_pushinteger(L, pgid);
    return 1;
}

static int l_tcsetpgrp(lua_State *L)
{
    int fd = check_fd(L, 1);
    return result(L, tcsetpgrp(fd, (pid_t)luaL_checkinteger(L, 2)), NULL);
}

// winsize(fd): rows, columns.
static int l_winsize(lua_State *L)
{
    struct winsize ws;
    if (ioctl(check_fd(L, 1), TIOCGWINSZ, &ws) == -1)
        return fail(L, NULL);
    lua_pushinteger(L, ws.ws_row);
    lua_pushinteger(L, ws.ws_col);
    return 2;
}

// --- time

// sleep(seconds): fractions allowed.
static int l_sleep(lua_State *L)
{
    lua_Number s = luaL_checknumber(L, 1);
    luaL_argcheck(L, s >= 0, 1, "negative time");
    unsigned whole = (unsigned)s;
    if (whole > 0)
        sleep(whole);
    useconds_t rest = (useconds_t)((s - whole) * 1e6);
    if (rest > 0)
        usleep(rest);
    return 0;
}

// clock_gettime(): seconds, nanoseconds of the real-time clock.
static int l_clock_gettime(lua_State *L)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) == -1)
        return fail(L, NULL);
    lua_pushinteger(L, ts.tv_sec);
    lua_pushinteger(L, ts.tv_nsec);
    return 2;
}

// clock_settime(seconds [, nanoseconds]): also sets the board's clock chip.
static int l_clock_settime(lua_State *L)
{
    struct timespec ts = {
        .tv_sec = (time_t)luaL_checkinteger(L, 1),
        .tv_nsec = (long)luaL_optinteger(L, 2, 0),
    };
    return result(L, clock_settime(CLOCK_REALTIME, &ts), NULL);
}

int luaopen_posix(lua_State *L)
{
    static const luaL_Reg fd_methods[] = {
        { "read", l_read },
        { "write", l_write },
        { "seek", l_seek },
        { "truncate", l_truncate },
        { "stat", l_fstat },
        { "isatty", l_isatty },
        { "fileno", fd_fileno },
        { "nonblock", l_nonblock },
        { "dup", l_dup },
        { "sync", l_fsync },
        { "close", fd_close },
        { NULL, NULL },
    };
    static const luaL_Reg fd_meta[] = {
        { "__gc", fd_collect },
        { "__close", fd_collect },
        { "__tostring", fd_tostring },
        { "__index", NULL },
        { NULL, NULL },
    };
    static const luaL_Reg functions[] = {
        { "open", l_open },
        { "read", l_read },
        { "write", l_write },
        { "seek", l_seek },
        { "truncate", l_truncate },
        { "fstat", l_fstat },
        { "isatty", l_isatty },
        { "close", l_close },
        { "pipe", l_pipe },
        { "nonblock", l_nonblock },
        { "dup", l_dup },
        { "dup2", l_dup2 },
        { "fsync", l_fsync },
        { "openpty", l_openpty },
        { "getentropy", l_getentropy },
        { "poll", l_poll },
        { "mq_open", l_mq_open },
        { "mq_send", l_mq_send },
        { "mq_receive", l_mq_receive },
        { "mq_getattr", l_mq_getattr },
        { "mq_unlink", l_mq_unlink },
        { "mq_close", fd_close },
        { "stat", l_stat },
        { "dir", l_dir },
        { "mkdir", l_mkdir },
        { "rmdir", l_rmdir },
        { "chdir", l_chdir },
        { "getcwd", l_getcwd },
        { "access", l_access },
        { "utime", l_utime },
        { "spawn", l_spawn },
        { "spawnp", l_spawnp },
        { "wait", l_wait },
        { "kill", l_kill },
        { "getpid", l_getpid },
        { "setenv", l_setenv },
        { "unsetenv", l_unsetenv },
        { "tcgetattr", l_tcgetattr },
        { "tcsetattr", l_tcsetattr },
        { "tcgetpgrp", l_tcgetpgrp },
        { "tcsetpgrp", l_tcsetpgrp },
        { "winsize", l_winsize },
        { "sleep", l_sleep },
        { "clock_gettime", l_clock_gettime },
        { "clock_settime", l_clock_settime },
        { NULL, NULL },
    };
    luaL_newmetatable(L, FD_TYPE);
    luaL_setfuncs(L, fd_meta, 0);
    luaL_newlib(L, fd_methods);
    lua_setfield(L, -2, "__index");
    lua_pop(L, 1);

    luaL_newlib(L, functions);
    return 1;
}
