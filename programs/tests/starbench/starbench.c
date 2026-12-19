// starbench: measures the starfield screen saver's frames (task 16.63a).
// A test program run by hand, not a battery file.
//
//   starbench [-n STARS] [-s SECONDS]
//
// Draws the first STARS stars of the starfield's sky (0-200, default 200; 0
// is the clear alone) full screen with the saver's update, draw and speed,
// for SECONDS (1-60, default 5) or until a key (after the first 500 ms).
// Then prints the time between
// draws, the updates between them and the bytes asked for per frame, all taken from
// its own callbacks (the library is not changed).
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include <game.h>

#include "starbench_stats.h"
#include "starfield_sky.h"

#define FPS 60                  // as starfield.c
#define SPEED 0.35f
#define BYTES_CLEAR 2           // command sizes on the card link
#define BYTES_PIXEL 6
#define BYTES_RECT 11
#define IGNORE_MS 500           // as starfield.c: the key that started it does not end it

static sky the_sky;
static sb_args args;
static sb_stats stats;

static int64_t now_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static void update(void *user)
{
    (void)user;
    sb_on_update(&stats);
    sky_step(&the_sky, SPEED, 1.0f / FPS);
    if (game_ticks() >= (uint32_t)args.seconds * 1000)
        game_quit();
}

static void draw(void *user)
{
    (void)user;
    uint32_t bytes = BYTES_CLEAR;
    game_clear(0);
    for (int i = 0; i < args.stars; i++) {
        sky_dot d;
        if (!sky_project(&the_sky.star[i], &d))
            continue;
        if (d.size == 1) {
            game_pixel(d.x, d.y, d.color);
            bytes += BYTES_PIXEL;
        } else {
            game_rect(d.x, d.y, d.size, d.size, d.color, true);
            bytes += BYTES_RECT;
        }
    }
    sb_on_draw(&stats, now_us(), bytes);
}

static void event(const game_event *ev, void *user)
{
    (void)user;
    if (ev->type == GAME_EV_QUIT || (ev->type == GAME_EV_KEY_DOWN && game_ticks() >= IGNORE_MS))
        game_quit();
}

int main(int argc, char **argv)
{
    if (sb_parse_args(argc, argv, &args) < 0) {
        fprintf(stderr, "usage: starbench [-n STARS (0-%d)] [-s SECONDS (1-%d)]\n",
                SB_STARS_MAX, SB_SECONDS_MAX);
        return 2;
    }
    if (game_open("starbench", GAME_FULLSCREEN) < 0) {
        fprintf(stderr, "starbench: can't open the screen: %s\n", strerror(errno));
        return 1;
    }
    sb_stats_init(&stats);
    sky_init(&the_sky, 12345);      // fixed: runs compare the same sky
    game_callbacks cb = { update, draw, event };
    int r = game_run(&cb, NULL);
    int fps = game_fps();
    game_close();
    if (r < 0) {
        fprintf(stderr, "starbench: game_run: %s\n", strerror(errno));
        return 1;
    }
    sb_report(stdout, &stats, &args, fps);
    return 0;
}
