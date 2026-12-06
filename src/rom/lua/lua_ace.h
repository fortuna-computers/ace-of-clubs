// Ace of Clubs settings for Lua, forced into every Lua source file
// (main/rom.cmake, program_cflags_lua) so the upstream files stay unchanged.
#pragma once

#include <sys/wait.h>

// os.execute and io.close on a pipe: turn system()'s wait status into the
// exit code. Upstream does this only with LUA_USE_POSIX, which would also
// turn on calls the kernel doesn't export (popen, mkstemp...).
#define l_inspectstat(stat, what) \
    if (WIFEXITED(stat)) { stat = WEXITSTATUS(stat); }
