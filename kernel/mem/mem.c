// Tracked allocations: each block has a header linking it into its owner's
// list (doubly linked, so freeing one is O(1)).
#include "mem.h"

#include <errno.h>
#include <stdint.h>
#include <string.h>

#include "mem_raw.h"

#define MAGIC 0x4D454D42u   // "MEMB": a live block

struct mem_block {
    uint32_t magic;
    uint32_t kind;
    mem_block_t *next;
    mem_block_t *prev;
    const mem_list_t *list;   // owner
    size_t size;              // bytes asked for
};

// The user data follows the header, so the header keeps it 8-byte aligned.
_Static_assert(sizeof(mem_block_t) % 8 == 0, "mem_block_t breaks alignment");

static void *data_of(mem_block_t *b)
{
    return b + 1;
}

static mem_block_t *block_of(const void *ptr)
{
    return (mem_block_t *)ptr - 1;
}

static void list_add(mem_list_t *list, mem_block_t *b)
{
    b->list = list;
    b->prev = NULL;
    b->next = list->head;
    if (list->head != NULL)
        list->head->prev = b;
    list->head = b;
    list->used[b->kind] += b->size;
    list->blocks[b->kind]++;
}

static void list_remove(mem_list_t *list, mem_block_t *b)
{
    if (b->prev != NULL)
        b->prev->next = b->next;
    else
        list->head = b->next;
    if (b->next != NULL)
        b->next->prev = b->prev;
    list->used[b->kind] -= b->size;
    list->blocks[b->kind]--;
}

static void release(mem_block_t *b)
{
    b->magic = 0;   // a second free of it is usually caught
    mem_raw_free(b);
}

void *mem_alloc(mem_list_t *list, mem_kind_t kind, size_t size)
{
    if ((unsigned)kind >= MEM_KINDS || size > SIZE_MAX - sizeof(mem_block_t))
        return NULL;
    mem_block_t *b = mem_raw_alloc(kind, sizeof *b + size);
    if (b == NULL)
        return NULL;
    b->magic = MAGIC;
    b->kind = kind;
    b->size = size;
    list_add(list, b);
    return data_of(b);
}

bool mem_owns(const mem_list_t *list, const void *ptr)
{
    // A bad pointer must fail here, not fault while the header is read.
    if (ptr == NULL || (uintptr_t)ptr % _Alignof(mem_block_t) != 0 ||
        (uintptr_t)ptr < sizeof(mem_block_t))
        return false;
    const mem_block_t *b = block_of(ptr);
    if (!mem_raw_in_heap(b, sizeof *b))
        return false;
    return b->magic == MAGIC && b->list == list;
}

void *mem_realloc(mem_list_t *list, void *ptr, size_t size)
{
    if (ptr == NULL)
        return mem_alloc(list, MEM_PSRAM, size);
    if (!mem_owns(list, ptr))
        return NULL;
    mem_block_t *old = block_of(ptr);
    void *fresh = mem_alloc(list, old->kind, size);
    if (fresh == NULL)
        return NULL;
    memcpy(fresh, ptr, old->size < size ? old->size : size);
    list_remove(list, old);
    release(old);
    return fresh;
}

int mem_release(mem_list_t *list, void *ptr)
{
    if (ptr == NULL)
        return 0;
    if (!mem_owns(list, ptr))
        return -EINVAL;
    mem_block_t *b = block_of(ptr);
    list_remove(list, b);
    release(b);
    return 0;
}

size_t mem_list_bytes(const mem_list_t *list, mem_kind_t kind)
{
    if ((unsigned)kind >= MEM_KINDS)
        return 0;
    return list->used[kind] + list->blocks[kind] * sizeof(mem_block_t);
}

size_t mem_free_all(mem_list_t *list)
{
    size_t count = 0;
    while (list->head != NULL) {
        mem_block_t *b = list->head;
        list_remove(list, b);
        release(b);
        count++;
    }
    return count;
}
