// The game library's real clock (game_backend.h); the host tests link
// the fake's, which waiting moves on.
#include "game_backend.h"

#include <time.h>

int64_t gb_now_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}
