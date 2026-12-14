// Ace of Clubs settings for Lua, forced into every Lua source file
// (kernel/main/rom.cmake, program_cflags_lua) so the upstream files stay unchanged.
#pragma once

#include <sys/wait.h>

// os.execute and io.close on a pipe: turn system()'s wait status into the
// exit code. Upstream does this only with LUA_USE_POSIX, which would also
// turn on calls the kernel doesn't export (popen, mkstemp...).
#define l_inspectstat(stat, what) \
    if (WIFEXITED(stat)) { stat = WEXITSTATUS(stat); }

// C modules: require loads them with the kernel's dlopen (<dlfcn.h>, one copy
// per process; .claude/modules/apps/interpreter.md).
#define LUA_USE_DLOPEN

// Where require looks: modules installed on the card, then the built-in ones
// in the ROM disk, then the current directory. LUA_PATH and LUA_CPATH in the
// environment override these, as upstream.
#define LUA_PATH_DEFAULT \
    "/sd/lib/lua/?.lua;/sd/lib/lua/?/init.lua;" \
    "/sys/lualib/?.lua;/sys/lualib/?/init.lua;" \
    "./?.lua;./?/init.lua"
#define LUA_CPATH_DEFAULT "/sd/lib/lua/?.so;/sys/lualib/?.so;./?.so"
