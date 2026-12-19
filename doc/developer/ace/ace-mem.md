# ace/mem.h

How much memory the system has and has free. The computer has two heaps: internal RAM (fast, small, shared with the kernel; programs take from it with `ace_malloc_fast`) and PSRAM (8 MB, where `malloc` gets its blocks and programs' code lives). What each process holds is in [`ace_proc_list`](ace-proc.md#ace_proc_list).

The calls return -1 and set `errno` on failure. In Lua, a failure gives `nil, message, errno`, as `io.open` does.

## Functions

- [`ace_mem_info`](#ace_mem_info)
- [`ace_mem_parts`](#ace_mem_parts)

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

## ace_mem_parts

### Synopsis

```c fragment
enum { ACE_MEM_SRAM, ACE_MEM_PSRAM, ACE_MEM_FLASH };
enum { ACE_MEM_USED, ACE_MEM_FRAGMENTED, ACE_MEM_FREE };
#define ACE_MEM_PARTS_MAX 8
#define ACE_MEM_NAME_MAX 16

typedef struct {
    char name[ACE_MEM_NAME_MAX];   // "Programs", "Fragmentation", ...
    size_t bytes;
    int kind;   // ACE_MEM_USED, ACE_MEM_FRAGMENTED or ACE_MEM_FREE
} ace_mem_part_t;

int ace_mem_parts(int memory, ace_mem_part_t *out, int max);
```

Lua: `ace.mem_parts("sram"|"psram"|"flash")` returns an array of
`{name=, bytes=, kind="used"|"fragmented"|"free"}`. Any other name raises an
argument error.

### Description

Splits one memory into named parts by what they hold, the way the Settings
Memory page draws them. It fills up to `max` parts into `out`, always in the
order below. A part of 0 bytes is still listed, so a part keeps its position.

**SRAM** (the chip's 512 KB of internal RAM):

| Part | What it holds |
|---|---|
| System | RAM outside the heap: code, static data, caches |
| Kernel | the rest of the used heap |
| Programs | `ace_malloc_fast` blocks, with their headers |
| Stacks | program threads' stacks of 16 KB or less |
| Fragmentation | free blocks under 4 KB |
| Free | the other free blocks |

**PSRAM**:

| Part | What it holds |
|---|---|
| Programs | code and `malloc` blocks, with their headers |
| Stacks | program threads' stacks over 16 KB |
| RAM drive | `/tmp`'s block (0 with no RAM drive) |
| Kernel | the rest, PSRAM outside the heap included |
| Fragmentation | free blocks under 4 KB |
| Free | the other free blocks |

**Flash**, in address order:

| Part | What it holds |
|---|---|
| Boot | the bootloader and partition table, before the first partition |
| Settings | the other partitions: `nvs`, `phy_init` |
| Firmware | the kernel's image |
| Firmware room | the rest of its partition (free) |
| ROM disk | the `/sys` image |
| ROM disk room | the rest of its partition (free) |

The free blocks are found by walking the heap: a free block under 4 KB is too
small for most requests, so it counts as fragmentation. Fragmentation plus Free
is the heap's free memory, as [`ace_mem_info`](#ace_mem_info) gives it. The
figures are taken a moment apart, so the parts may not add up to the chip's
size exactly; a part never goes below 0. Memory the kernel takes for a program
(a `FILE` buffer, a thread's record) counts as Kernel. Ended processes not yet
waited for still hold their code.

The flash parts do not change while the system runs: the first call works them
out and later calls repeat them.

### Return value

How many parts were filled (6 for every memory, at most `max`; 0 when `max` is
0 or less), or -1.

### Errors

- `EINVAL`: `memory` is not `ACE_MEM_SRAM`, `ACE_MEM_PSRAM` or `ACE_MEM_FLASH`.
- `EFAULT`: `out` is `NULL` and `max` is over 0.
- `ENOMEM`: no memory to read the flash's layout (first `ACE_MEM_FLASH` call).
