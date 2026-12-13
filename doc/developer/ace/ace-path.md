# ace/path.h

Path handling: the kernel's own, shared with programs. Pure string work: nothing is looked up on disk.

## Functions

- [`ace_path_resolve`](#ace_path_resolve)

## ace_path_resolve

### Synopsis

```c fragment
#define ACE_PATH_SIZE 256   // the longest path the kernel takes, '\0' included

bool ace_path_resolve(const char *cwd, const char *path, char *out, size_t size);
```

Lua: `ace.path_resolve(cwd, path)`

### Description

Resolves `path` (absolute, or relative to `cwd`) into a clean absolute path: no `.`, `..`, repeated or trailing slashes. `..` at the root stays at the root. An empty `path` gives `cwd`.

### Parameters

- `cwd`: the directory relative paths start from
- `path`: the path
- `out, size`: the result

### Return value

`true`, or `false` if the path does not fit in `size` bytes (the `'\0'` included) at any step, even one later undone by `..`; `out` is then undefined. In Lua: the resolved path.
