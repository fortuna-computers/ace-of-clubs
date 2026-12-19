# dlfcn.h

Loading modules (shared objects, such as Lua C modules) into the calling process.

## Functions

**Supported:** `dlopen`, `dlsym`, `dlclose`, `dlerror`

## Different from POSIX

- Each process gets its own copy of the module, freed when the process ends. Opening the same path twice gives the same handle, counted.
- The module's undefined names resolve against the program's own exported functions, then the process's shared libraries, then the system's calls.
- A module may need shared libraries (linked against them: its `DT_NEEDED` entries, [processes](../../internals/processes.md#shared-libraries)): they load with it, or the process's copy is used if it has one already; they stay until the process ends.
- `dlsym` finds functions only; `RTLD_GLOBAL` has no effect and every name is bound at load (as `RTLD_NOW`).
- `dlopen(NULL)` fails. A path with no `/` is looked up in the current directory (there is no library path); a relative path starts at the current directory.
- `dlerror` names the file and the missing symbol (`/sys/tests/luamod.so: undefined symbol: lua_pushinteger`), or the missing library and the module that needs it (`libdlmissing.so.1: not found (needed by /sys/tests/dlmodmissing.so)`); the message lasts until the next failing call.

## Example

See [the dlopen example](../examples/ex-dlopen.md).
