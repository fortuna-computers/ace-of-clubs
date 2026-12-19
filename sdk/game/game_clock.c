// The game loop's time (task 9.17a): the fixed step and the fps count. Pure
// arithmetic on microsecond times, so the host tests drive it directly.
#include "game_internal.h"

void gclock_init(gclock *c, int fps, int64_t now_us)
{
    gclock_set_fps(c, fps);
    c->acc_us = c->step_us;
    c->last_us = now_us;
}

void gclock_set_fps(gclock *c, int fps)
{
    c->step_us = 1000000 / fps;
}

int gclock_advance(gclock *c, int64_t now_us)
{
    if (now_us > c->last_us)
        c->acc_us += now_us - c->last_us;
    c->last_us = now_us;
    int steps = (int)(c->acc_us / c->step_us);
    if (steps > GCLOCK_MAX_STEPS) {
        // Too far behind: run a few steps and drop the rest of the time,
        // so a slow frame can't make the next one slower still.
        c->acc_us %= c->step_us;
        return GCLOCK_MAX_STEPS;
    }
    c->acc_us -= (int64_t)steps * c->step_us;
    return steps;
}

int64_t gclock_wait_us(const gclock *c)
{
    return c->step_us - c->acc_us;
}

void gfps_init(gfps *f, int64_t now_us)
{
    f->sec_start_us = now_us;
    f->count = 0;
    f->last = 0;
}

// Close the seconds that have ended by now.
static void roll(gfps *f, int64_t now_us)
{
    int64_t passed = now_us - f->sec_start_us;
    if (passed < 1000000)
        return;
    f->last = passed < 2000000 ? f->count : 0;   // a whole second without frames: 0
    f->count = 0;
    f->sec_start_us += passed / 1000000 * 1000000;
}

void gfps_frame(gfps *f, int64_t now_us)
{
    roll(f, now_us);
    f->count++;
}

int gfps_get(gfps *f, int64_t now_us)
{
    roll(f, now_us);
    return f->last;
}

void gpace_init(gpace *p)
{
    *p = (gpace){ 0 };
}

bool gpace_ready(gpace *p, int64_t now_us)
{
    if (p->in_flight > 0 && now_us - p->sent_us >= GPACE_TIMEOUT_US) {
        p->in_flight = 0;
        p->misses++;
    }
    return p->in_flight < GPACE_MAX_IN_FLIGHT;
}

void gpace_sent(gpace *p, int64_t now_us)
{
    p->in_flight++;
    p->sent_us = now_us;
}

void gpace_shown(gpace *p)
{
    if (p->in_flight > 0)
        p->in_flight--;
    else
        p->late++;
}

void gpace_reset(gpace *p)
{
    p->in_flight = 0;
}

int64_t gpace_wait_us(const gpace *p, int64_t now_us)
{
    if (p->in_flight == 0)
        return -1;
    int64_t left = p->sent_us + GPACE_TIMEOUT_US - now_us;
    return left > 0 ? left : 0;
}
