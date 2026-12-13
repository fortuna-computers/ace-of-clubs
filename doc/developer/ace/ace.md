# ace.h

The core of the system's own calls. Every Ace of Clubs function starts with `ace_`. The other areas have their own headers (`ace/AREA.h`), listed in [Ace of Clubs headers](README.md).

`ACE_API_VERSION` (1) is the version of the interface. It goes up when calls are added (never removed or changed), so code can test it with `#if`. A program that uses a call the running kernel lacks is refused by the loader, which names the call.

## Functions

- [`ace_malloc_fast`](#ace_malloc_fast)
- [`ace_kshell`](#ace_kshell)

## ace_malloc_fast

### Synopsis

```c fragment
void *ace_malloc_fast(size_t size);
```

### Description

Like `malloc`, but in the chip's internal RAM: faster than PSRAM, but small and shared with the system.

### Parameters

- `size`: bytes to allocate

### Return value

A pointer, or `NULL` when internal RAM runs low (the system keeps a reserve). Fall back to `malloc` when speed is not essential.

### Notes

Release the block with `free()`; `realloc()` keeps it in internal RAM. Like every block, it is freed when the process ends. `ps` shows it as the process's fast memory.

## ace_kshell

### Synopsis

```c fragment
void ace_kshell(void);
```

Lua: `ace.kshell()`

### Description

Enters [kshell](../../user/kshell.md), as the BOOT button does: the computer freezes (the caller with it) and kshell takes the terminal on a screen of its own. Its `exit` brings this screen back and everything goes on where it stopped.

### Return value

Nothing (in Lua: `true`).

### Notes

The caller may run on briefly before the freeze takes hold. If kshell is already running, nothing happens. The graphics card is left in terminal mode afterwards.
