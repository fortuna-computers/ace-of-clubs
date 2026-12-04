# System calls (API)

Part of the kernel. See [design.md](../../design.md) for the overview.

Each program records only the names of the OS functions it uses; elf\_loader resolves them at load time from the OS symbol table. Programs need recompiling only when the ABI changes. ABI rules:

- Never change an exported function's signature; add a new function (CreateWindow → CreateWindowEx).
- Only add symbols; never remove them.
- Hide OS structs behind opaque handles (like HWND).
- Expose an API version that programs can check and the loader can enforce.

Now: the exported symbols are listed in `src/kernel/loader/symbols.txt`, one per line: a newlib function passed through (`strlen`), or a name mapped to a kernel function (`exit proc_exit`). The build generates the loader's table from it and checks every program in `src/rom/` against it. Exported today: the newlib internals the standard headers expand to (`__getreent`, `__errno`, `_ctype_`), and common stdio, stdlib, string, ctype, math and time functions. No OS-specific calls yet. See [loader](loader.md).

Related: [processes](processes.md) (ELF loading), [loader](loader.md).
