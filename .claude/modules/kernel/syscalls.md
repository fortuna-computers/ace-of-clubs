# System calls (API)

Part of the kernel. See [design.md](../../design.md) for the overview.

Each program records only the names of the OS functions it uses; the [loader](loader.md) resolves them at load time from the OS symbol table. Programs need recompiling only when the ABI changes. ABI rules:

- Never change an exported function's signature; add a new function (CreateWindow → CreateWindowEx).
- Only add symbols; never remove them.
- Hide OS structs behind opaque handles (like HWND).
- Expose an API version that programs can check and the loader can enforce.

Now: the exported symbols are listed in `sdk/symbols.txt`, one per line: a newlib function passed through (`strlen`), or a name mapped to a kernel function (`exit proc_exit`). The firmware build generates the loader's table from it, and the SDK's build recipes (`sdk/`) check every program against it. Exported today: the newlib internals the standard headers expand to (`__getreent`, `__errno`, `_ctype_`), and common stdio, stdlib, string, ctype, math, time, `setjmp`/`longjmp` and locale functions (the set Lua needs). Where newlib's version would act on the whole chip or on shared state, the name maps to the kernel's (`abort`, `setlocale`, `signal`, `system`, `tmpfile`, `tmpnam`; see [processes](processes.md)). File descriptors and the current directory: `open`, `close`, `read`, `write`, `lseek`, `isatty`, `fileno`, `fdopen`, `chdir`, `getcwd`; every call that takes a path is the kernel's, so relative paths work (see [files](files.md)). No OS-specific calls yet besides `malloc_fast`. See [loader](loader.md).

Related: [processes](processes.md) (ELF loading), [loader](loader.md).
