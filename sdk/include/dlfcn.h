// Ace of Clubs <dlfcn.h>: load a module (a shared object, such as a Lua C
// module) into the calling process. newlib has no dlfcn.h; this is POSIX's,
// with these limits (.claude/modules/kernel/loader.md):
// - Each process gets its own copy of a module, freed when it ends.
// - A module's undefined names resolve against the program's exported
//   functions first, then the kernel's (sdk/symbols.txt); never against
//   other modules, so RTLD_GLOBAL has no effect. Every name is bound at load,
//   as with RTLD_NOW.
// - dlsym finds functions only, never variables.
// - dlopen(NULL) fails. A relative path starts at the current directory
//   (no library search path).
#pragma once

#define RTLD_LAZY   0x1
#define RTLD_NOW    0x2
#define RTLD_LOCAL  0x0
#define RTLD_GLOBAL 0x100

void *dlopen(const char *path, int mode);
void *dlsym(void *restrict handle, const char *restrict name);
int dlclose(void *handle);
char *dlerror(void);
