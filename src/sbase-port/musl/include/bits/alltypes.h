// Shim for musl's regex.h (ACE port): the types it asks for with __NEED_*,
// taken from newlib's headers instead of musl's generated ones.
#pragma once
#include <stddef.h>
#include <sys/types.h>
typedef ssize_t regoff_t;
