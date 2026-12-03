# System calls (API)

Part of the kernel. See [design.md](../../design.md) for the overview.

Each program records only the names of the OS functions it uses; elf\_loader resolves them at load time from the OS symbol table. Programs need recompiling only when the ABI changes. ABI rules:

- Never change an exported function's signature; add a new function (CreateWindow → CreateWindowEx).
- Only add symbols; never remove them.
- Hide OS structs behind opaque handles (like HWND).
- Expose an API version that programs can check and the loader can enforce.

Related: [processes](processes.md) (ELF loading).
