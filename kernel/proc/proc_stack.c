// The stack placement rule (16.52): small stacks stay in fast internal RAM
// while there is room, and fall back to PSRAM instead of failing the spawn.
#include "proc_stack.h"

bool proc_stack_in_psram(size_t size, size_t internal_free, size_t internal_largest)
{
    if (size > STACK_INTERNAL_MAX || size > internal_largest)
        return true;
    return internal_free < size + STACK_INTERNAL_RESERVE;
}
