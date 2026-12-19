// Memory: tracked allocations, so everything an owner (a process) took can
// be found and freed at once.
//
// Each block carries a small header that links it into its owner's list and
// says which kind of RAM it is in. The module knows nothing of processes:
// the caller keeps one mem_list_t per owner and serializes the calls on it.
//
//   MEM_PSRAM  the 8 MB PSRAM: plenty, slower (behind the cache).
//   MEM_FAST   internal RAM: fast but small, shared with the kernel and every
//              task's stack. An allocation that would leave less than
//              MEM_FAST_RESERVE bytes of it free is refused.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#define MEM_FAST_RESERVE (64 * 1024)   // internal RAM kept for the kernel

typedef enum {
    MEM_PSRAM,
    MEM_FAST,
    MEM_KINDS
} mem_kind_t;

typedef struct mem_block mem_block_t;

// ESP-IDF's heap for one kind, as it is now (the numbers can be stale by
// the time the caller reads them). MEM_FAST_RESERVE is not subtracted.
typedef struct { size_t total, free, largest, min_free; } mem_heap_info_t;
void mem_heap_info(mem_kind_t kind, mem_heap_info_t *out);

// The free bytes of kind's heap, split by walking its blocks: *small gets
// the free blocks under small_below bytes (too small for most requests: the
// heap's fragmentation), *big the rest. Locks the heap while it walks.
void mem_heap_free_split(mem_kind_t kind, size_t small_below, size_t *small, size_t *big);

// One owner's blocks. Zero it (or use MEM_LIST_INIT) before first use.
typedef struct {
    mem_block_t *head;
    size_t used[MEM_KINDS];   // bytes the owner asked for, per kind
    size_t blocks[MEM_KINDS]; // live blocks, per kind
} mem_list_t;

#define MEM_LIST_INIT { 0 }

// A new block of size bytes in RAM of the given kind, owned by list.
// size 0 gives a unique pointer. Returns NULL when that RAM runs out.
void *mem_alloc(mem_list_t *list, mem_kind_t kind, size_t size);

// Resize ptr's block, keeping its kind and contents (up to the smaller
// size). ptr NULL is mem_alloc(list, MEM_PSRAM, size). Returns the new
// pointer, or NULL when memory runs out (ptr stays valid) or ptr is not a
// block of list (see mem_owns).
void *mem_realloc(mem_list_t *list, void *ptr, size_t size);

// Free ptr's block. ptr NULL does nothing. Returns 0, or -EINVAL when ptr
// is not a live block of list (nothing is freed).
int mem_release(mem_list_t *list, void *ptr);

// Whether ptr is a live block of list.
bool mem_owns(const mem_list_t *list, const void *ptr);

// The heap bytes list's blocks of kind take: what the owner asked for plus
// each block's header.
size_t mem_list_bytes(const mem_list_t *list, mem_kind_t kind);

// Free every block of list. Returns how many there were.
size_t mem_free_all(mem_list_t *list);
