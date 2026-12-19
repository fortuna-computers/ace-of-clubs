// ssl.core (task 8.17): the C part of the Lua `ssl` module. Two plain
// functions on a file descriptor; the connection object is ssl.lua's, which
// wraps a LuaSocket TCP object (kernel TLS is invisible on the fd).
#include <errno.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>

#include <ace/tls.h>

#include "lauxlib.h"
#include "lua.h"

static void set_timeouts(int fd, double seconds)
{
    struct timeval tv = { (time_t)seconds, (suseconds_t)((seconds - (time_t)seconds) * 1e6) };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
}

static const char *errno_text(int e)
{
    switch (e) {
    case ETIMEDOUT: return "timeout";    // LuaSocket's word
    case ENOTCONN: return "socket not connected";
    case EALREADY: return "already TLS";
    case ENFILE: return "too many TLS sessions";
    case EINTR: return "interrupted";
    default: return strerror(e);
    }
}

// start(fd, host|nil, cafile|nil, noverify, timeout|nil) -> true | nil, message
static int core_start(lua_State *L)
{
    int fd = (int)luaL_checkinteger(L, 1);
    ace_tls_opts_t opts = {
        .hostname = luaL_optstring(L, 2, NULL),
        .ca_file = luaL_optstring(L, 3, NULL),
        .flags = lua_toboolean(L, 4) ? ACE_TLS_NO_VERIFY : 0,
    };
    double timeout = luaL_optnumber(L, 5, 0);
    char err[160] = "";

    if (timeout > 0) set_timeouts(fd, timeout);
    int rc = ace_tls_start(fd, &opts, err, sizeof err);
    int e = errno;
    set_timeouts(fd, 0);
    if (rc == 0) {
        lua_pushboolean(L, 1);
        return 1;
    }
    lua_pushnil(L);
    lua_pushstring(L, e == ETIMEDOUT || err[0] == '\0' ? errno_text(e) : err);
    return 2;
}

// info(fd) -> table | nil, message
static int core_info(lua_State *L)
{
    ace_tls_info_t in;
    if (ace_tls_info((int)luaL_checkinteger(L, 1), &in) != 0) {
        lua_pushnil(L);
        lua_pushstring(L, errno_text(errno));
        return 2;
    }
    lua_createtable(L, 0, 7);
    lua_pushstring(L, in.version); lua_setfield(L, -2, "protocol");
    lua_pushstring(L, in.cipher); lua_setfield(L, -2, "cipher");
    lua_pushstring(L, in.subject); lua_setfield(L, -2, "subject");
    lua_pushstring(L, in.issuer); lua_setfield(L, -2, "issuer");
    lua_pushinteger(L, (lua_Integer)in.not_after); lua_setfield(L, -2, "notafter");
    lua_pushboolean(L, in.verified); lua_setfield(L, -2, "verified");
    char hex[65];
    for (int i = 0; i < 32; i++)
        snprintf(hex + 2 * i, 3, "%02x", in.fingerprint[i]);
    lua_pushstring(L, hex); lua_setfield(L, -2, "fingerprint");
    return 1;
}

int luaopen_ssl_core(lua_State *L)
{
    static const luaL_Reg funcs[] = {
        { "start", core_start }, { "info", core_info }, { NULL, NULL },
    };
    luaL_newlib(L, funcs);
    return 1;
}
