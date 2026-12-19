// Host unit tests for tracked allocations (mem.c).
// Run with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mem.h"
#include "mem_raw.h"

// Fake raw allocator: plain malloc, counts live blocks per kind, and can be
// told to fail.
static int live[MEM_KINDS];
static int fail_next;

void *mem_raw_alloc(mem_kind_t kind, size_t size)
{
    if (fail_next) {
        fail_next = 0;
        return NULL;
    }
    // Remember the kind just before the block, to count frees.
    unsigned char *p = malloc(size + 16);
    if (p == NULL)
        return NULL;
    p[0] = (unsigned char)kind;
    live[kind]++;
    return p + 16;
}

// The host heap is anywhere, except the low page the tests use as "outside".
bool mem_raw_in_heap(const void *ptr, size_t size)
{
    (void)size;
    return (uintptr_t)ptr >= 0x10000;
}

void mem_raw_free(void *ptr)
{
    unsigned char *p = (unsigned char *)ptr - 16;
    live[p[0]]--;
    free(p);
}

static void reset(void)
{
    memset(live, 0, sizeof live);
    fail_next = 0;
}

static void test_alloc_counts_bytes_per_kind(void)
{
    reset();
    mem_list_t l = MEM_LIST_INIT;
    void *a = mem_alloc(&l, MEM_PSRAM, 100);
    void *b = mem_alloc(&l, MEM_FAST, 30);
    assert(a != NULL && b != NULL && a != b);
    assert(l.used[MEM_PSRAM] == 100 && l.used[MEM_FAST] == 30);
    assert(live[MEM_PSRAM] == 1 && live[MEM_FAST] == 1);
    memset(a, 0xAA, 100);   // the whole block is usable
    assert(mem_release(&l, a) == 0);
    assert(l.used[MEM_PSRAM] == 0 && l.used[MEM_FAST] == 30);
    assert(live[MEM_PSRAM] == 0);
    assert(mem_release(&l, b) == 0);
    assert(l.head == NULL && live[MEM_FAST] == 0);
}

static void test_blocks_are_aligned(void)
{
    reset();
    mem_list_t l = MEM_LIST_INIT;
    for (size_t n = 1; n < 20; n++) {
        void *p = mem_alloc(&l, MEM_PSRAM, n);
        assert(((uintptr_t)p & 7) == 0);
    }
    mem_free_all(&l);
}

static void test_zero_size_gives_unique_pointers(void)
{
    reset();
    mem_list_t l = MEM_LIST_INIT;
    void *a = mem_alloc(&l, MEM_PSRAM, 0);
    void *b = mem_alloc(&l, MEM_PSRAM, 0);
    assert(a != NULL && b != NULL && a != b);
    assert(l.used[MEM_PSRAM] == 0);
    assert(mem_free_all(&l) == 2);
}

static void test_out_of_memory(void)
{
    reset();
    mem_list_t l = MEM_LIST_INIT;
    fail_next = 1;
    assert(mem_alloc(&l, MEM_FAST, 10) == NULL);
    assert(l.head == NULL && l.used[MEM_FAST] == 0);
    assert(mem_alloc(&l, MEM_PSRAM, SIZE_MAX - 4) == NULL);   // header overflow
    assert(mem_alloc(&l, (mem_kind_t)7, 10) == NULL);          // no such kind
    assert(l.head == NULL);
}

static void test_free_all_frees_every_block(void)
{
    reset();
    mem_list_t l = MEM_LIST_INIT;
    for (int i = 0; i < 5; i++)
        mem_alloc(&l, i % 2 ? MEM_FAST : MEM_PSRAM, 8);
    void *mid = mem_alloc(&l, MEM_PSRAM, 8);
    mem_alloc(&l, MEM_PSRAM, 8);
    assert(mem_release(&l, mid) == 0);   // a hole in the middle of the list
    assert(mem_free_all(&l) == 6);
    assert(live[MEM_PSRAM] == 0 && live[MEM_FAST] == 0);
    assert(l.head == NULL && l.used[MEM_PSRAM] == 0 && l.used[MEM_FAST] == 0);
    assert(mem_free_all(&l) == 0);
}

static void test_free_rejects_foreign_pointers(void)
{
    reset();
    mem_list_t mine = MEM_LIST_INIT, other = MEM_LIST_INIT;
    void *theirs = mem_alloc(&other, MEM_PSRAM, 16);
    assert(!mem_owns(&mine, theirs));
    assert(mem_release(&mine, theirs) == -EINVAL);
    assert(mem_owns(&other, theirs));          // untouched
    assert(other.used[MEM_PSRAM] == 16);

    // Not a block at all: zeroed memory has no magic.
    static uint64_t plain[8];
    assert(mem_release(&mine, &plain[4]) == -EINVAL);

    // Unaligned, tiny and outside-the-heap pointers fail without a read.
    assert(mem_release(&mine, (char *)&plain[4] + 1) == -EINVAL);
    assert(mem_release(&mine, (void *)0x40) == -EINVAL);
    assert(mem_release(&mine, (void *)0x20000001) == -EINVAL);

    assert(mem_release(&mine, NULL) == 0);
    assert(!mem_owns(&mine, NULL));
    mem_free_all(&other);
}

static void test_realloc_keeps_kind_and_contents(void)
{
    reset();
    mem_list_t l = MEM_LIST_INIT;
    char *p = mem_alloc(&l, MEM_FAST, 4);
    memcpy(p, "abc", 4);
    char *q = mem_realloc(&l, p, 100);
    assert(q != NULL && strcmp(q, "abc") == 0);
    assert(l.used[MEM_FAST] == 100 && l.used[MEM_PSRAM] == 0);
    assert(live[MEM_FAST] == 1);
    q = mem_realloc(&l, q, 2);   // shrink: keeps the first bytes
    assert(q[0] == 'a' && q[1] == 'b' && l.used[MEM_FAST] == 2);
    mem_free_all(&l);
}

static void test_realloc_edge_cases(void)
{
    reset();
    mem_list_t l = MEM_LIST_INIT, other = MEM_LIST_INIT;
    char *p = mem_realloc(&l, NULL, 10);   // like malloc, in PSRAM
    assert(p != NULL && l.used[MEM_PSRAM] == 10);

    fail_next = 1;
    assert(mem_realloc(&l, p, 50) == NULL);   // out of memory: p stays
    assert(mem_owns(&l, p) && l.used[MEM_PSRAM] == 10);

    void *theirs = mem_alloc(&other, MEM_PSRAM, 4);
    assert(mem_realloc(&l, theirs, 8) == NULL);
    assert(mem_owns(&other, theirs));
    mem_free_all(&l);
    mem_free_all(&other);
}

// Block counts and mem_list_bytes follow every way a block comes and goes.
static void test_block_counts(void)
{
    reset();
    mem_list_t l = MEM_LIST_INIT;
    void *a = mem_alloc(&l, MEM_PSRAM, 100);
    void *b = mem_alloc(&l, MEM_PSRAM, 20);
    void *c = mem_alloc(&l, MEM_FAST, 30);
    assert(l.blocks[MEM_PSRAM] == 2 && l.blocks[MEM_FAST] == 1);
    size_t header = mem_list_bytes(&l, MEM_FAST) - 30;
    assert(header > 0 && header % 8 == 0);
    assert(mem_list_bytes(&l, MEM_PSRAM) == 120 + 2 * header);

    a = mem_realloc(&l, a, 50);   // one block replaces another
    assert(a != NULL && l.blocks[MEM_PSRAM] == 2);
    assert(mem_list_bytes(&l, MEM_PSRAM) == 70 + 2 * header);

    fail_next = 1;
    assert(mem_alloc(&l, MEM_FAST, 8) == NULL);   // a failed one is not counted
    assert(l.blocks[MEM_FAST] == 1);

    assert(mem_release(&l, b) == 0);
    assert(l.blocks[MEM_PSRAM] == 1 && l.blocks[MEM_FAST] == 1);
    assert(mem_list_bytes(&l, MEM_KINDS) == 0);

    assert(mem_free_all(&l) == 2);
    assert(l.blocks[MEM_PSRAM] == 0 && l.blocks[MEM_FAST] == 0);
    assert(mem_list_bytes(&l, MEM_PSRAM) == 0 && mem_list_bytes(&l, MEM_FAST) == 0);
    (void)c;
}

int main(void)
{
    test_alloc_counts_bytes_per_kind();
    test_blocks_are_aligned();
    test_zero_size_gives_unique_pointers();
    test_out_of_memory();
    test_free_all_frees_every_block();
    test_free_rejects_foreign_pointers();
    test_realloc_keeps_kind_and_contents();
    test_realloc_edge_cases();
    test_block_counts();
    printf("test_mem: all tests passed\n");
    return 0;
}
