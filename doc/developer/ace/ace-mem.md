# ace/mem.h

How much memory the system has and has free. The computer has two heaps: internal RAM (fast, small, shared with the kernel; programs take from it with `ace_malloc_fast`) and PSRAM (8 MB, where `malloc` gets its blocks and programs' code lives). What each process holds is in [`ace_proc_list`](ace-proc.md#ace_proc_list).

The call returns -1 and sets `errno` on failure. In Lua, a failure gives `nil, message, errno`, as `io.open` does.

## Functions

- [`ace_mem_info`](#ace_mem_info)

## ace_mem_info

### Synopsis

```c fragment
typedef struct {
    size_t total;      // bytes the heap has
    size_t free;       // bytes free now
    size_t largest;    // the largest free block: the biggest single malloc that can succeed
    size_t min_free;   // the lowest `free` has been since boot
} ace_heap_info_t;

typedef struct {
    ace_heap_info_t internal;   // internal RAM (ace_malloc_fast; shared with the kernel)
    ace_heap_info_t psram;      // PSRAM (malloc)
} ace_mem_info_t;

int ace_mem_info(ace_mem_info_t *out);
```

Lua: `ace.mem_info()` returns `{ internal = {total=, free=, largest=, min_free=}, psram = {...} }`, in bytes.

### Description

Fills `*out` with the two heaps as they are now. Other tasks allocate and free all the time, so the numbers may be stale by the time you read them. The `internal` numbers are the whole heap: `ace_malloc_fast` still refuses an allocation that would leave less than 64 KB of internal RAM free.

### Return value

0, or -1.

### Errors

- `EFAULT`: `out` is `NULL`.
