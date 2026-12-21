# mem.h

Memory: tracked allocations, so everything an owner (a process) took can
be found and freed at once.

Each block carries a small header that links it into its owner's list and
says which kind of RAM it is in. The module knows nothing of processes:
the caller keeps one mem_list_t per owner and serializes the calls on it.

  MEM_PSRAM  the 8 MB PSRAM: plenty, slower (behind the cache).
  MEM_FAST   internal RAM: fast but small, shared with the kernel and every
             task's stack. An allocation that would leave less than
             MEM_FAST_RESERVE bytes of it free is refused.

Kernel-internal interface (not available to programs; programs use the calls in [Ace of Clubs headers](../../developer/ace/README.md) and the [POSIX headers](../../developer/posix/README.md)). Functions return `esp_err_t` (`ESP_OK` or an error) or `-errno`, as each description says.

## Functions

- [`mem_alloc`](#mem_alloc)
- [`mem_realloc`](#mem_realloc)
- [`mem_release`](#mem_release)
- [`mem_owns`](#mem_owns)
- [`mem_list_bytes`](#mem_list_bytes)
- [`mem_free_all`](#mem_free_all)
- [`mem_heap_free_split`](#mem_heap_free_split)
- [`mem_heap_info`](#mem_heap_info)

## Types and constants

```c fragment
#define MEM_FAST_RESERVE (64 * 1024)   // internal RAM kept for the kernel
```

```c fragment
typedef enum {
    MEM_PSRAM,
    MEM_FAST,
    MEM_KINDS
} mem_kind_t;
```

```c fragment
typedef struct mem_block mem_block_t;
```

One owner's blocks. Zero it (or use MEM_LIST_INIT) before first use.

```c fragment
typedef struct {
    mem_block_t *head;
    size_t used[MEM_KINDS];   // bytes the owner asked for, per kind
    size_t blocks[MEM_KINDS]; // live blocks, per kind
} mem_list_t;
```

```c fragment
#define MEM_LIST_INIT { 0 }
```

## mem_alloc

### Synopsis

```c fragment
void *mem_alloc(mem_list_t *list, mem_kind_t kind, size_t size);
```

### Description

A new block of size bytes in RAM of the given kind, owned by list.
size 0 gives a unique pointer. Returns NULL when that RAM runs out.

## mem_realloc

### Synopsis

```c fragment
void *mem_realloc(mem_list_t *list, void *ptr, size_t size);
```

### Description

Resize ptr's block, keeping its kind and contents (up to the smaller
size). ptr NULL is mem_alloc(list, MEM_PSRAM, size). Returns the new
pointer, or NULL when memory runs out (ptr stays valid) or ptr is not a
block of list (see mem_owns).

## mem_release

### Synopsis

```c fragment
int mem_release(mem_list_t *list, void *ptr);
```

### Description

Free ptr's block. ptr NULL does nothing. Returns 0, or -EINVAL when ptr
is not a live block of list (nothing is freed).

## mem_owns

### Synopsis

```c fragment
bool mem_owns(const mem_list_t *list, const void *ptr);
```

### Description

Whether ptr is a live block of list.

## mem_list_bytes

### Synopsis

```c fragment
size_t mem_list_bytes(const mem_list_t *list, mem_kind_t kind);
```

### Description

The heap bytes list's blocks of kind take: what the owner asked for plus
each block's header.

## mem_free_all

### Synopsis

```c fragment
size_t mem_free_all(mem_list_t *list);
```

### Description

Free every block of list. Returns how many there were.

## mem_heap_free_split

### Synopsis

```c fragment
void mem_heap_free_split(mem_kind_t kind, size_t small_below, size_t *small, size_t *big);
```

### Description

The free bytes of kind's heap, split by walking its blocks: *small gets
the free blocks under small_below bytes (too small for most requests: the
heap's fragmentation), *big the rest. Locks the heap while it walks.

## mem_heap_info

### Synopsis

```c fragment
typedef struct { size_t total, free, largest, min_free; } mem_heap_info_t;
void mem_heap_info(mem_kind_t kind, mem_heap_info_t *out);
```

### Description

ESP-IDF's heap for one kind, as it is now (the numbers can be stale by
the time the caller reads them). MEM_FAST_RESERVE is not subtracted.
