// Host test of proc_stack (16.52).
#include <assert.h>
#include <stdio.h>

#include "proc_stack.h"

#define KB 1024

static void test_room(void)
{
    assert(!proc_stack_in_psram(8 * KB, 100 * KB, 60 * KB));
    assert(!proc_stack_in_psram(16 * KB, 100 * KB, 16 * KB));
}

static void test_large(void)
{
    assert(proc_stack_in_psram(16 * KB + 1, 200 * KB, 100 * KB));
    assert(proc_stack_in_psram(64 * KB, 200 * KB, 100 * KB));
}

static void test_fragmented(void)
{
    // The 2026-12-22 board: 21 KB free, 7.5 KB largest, a 12 KB stack.
    assert(proc_stack_in_psram(12 * KB, 100 * KB, 7680));
    assert(proc_stack_in_psram(8 * KB, 100 * KB, 8 * KB - 1));
}

static void test_reserve(void)
{
    assert(!proc_stack_in_psram(12 * KB, 12 * KB + STACK_INTERNAL_RESERVE, 20 * KB));
    assert(proc_stack_in_psram(12 * KB, 12 * KB + STACK_INTERNAL_RESERVE - 1, 20 * KB));
    assert(proc_stack_in_psram(8 * KB, 0, 0));
}

int main(void)
{
    test_room();
    test_large();
    test_fragmented();
    test_reserve();
    printf("test_proc_stack: ok\n");
    return 0;
}
