# Example: load a module

Load a shared object into the process with `dlopen` and look up a function. The
module is a Lua C module built with the SDK, such as `sdk/example/hellomod.c`
([Getting started with the SDK](../getting-started-sdk.md)); Lua itself loads
such modules with `require`. Here the program only finds its entry point. See
[dlfcn.h](../posix/dlfcn.md).

## Example

C:

```c
#include <dlfcn.h>
#include <stdio.h>

int main(void)
{
    void *module = dlopen("/sd/lib/lua/hellomod.so", RTLD_NOW);
    if (module == NULL) {
        fprintf(stderr, "dlopen: %s\n", dlerror());
        return 1;
    }
    void *entry = dlsym(module, "luaopen_hellomod");
    printf("luaopen_hellomod is %s\n", entry != NULL ? "there" : "missing");
    dlclose(module);
    return 0;
}
```

Lua:

```lua
local hellomod = require "hellomod"      -- /sd/lib/lua/hellomod.so
print(hellomod.greet("you"))
print(hellomod.add(2, 3))
```
