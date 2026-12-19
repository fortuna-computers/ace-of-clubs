// starfield: the screen saver (task 9.29a). Stars fly towards you on the
// whole screen until the first key or mouse input.
//
//   starfield
//
// Meant to be run by the window manager after the idle time (no arguments),
// and by Settings' Preview. Full screen, silent. Ignores input for the first
// 500 ms, so the click or key that started it does not end it. Hides the
// mouse pointer (the library shows it again at the end).
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <game.h>

#include "starfield_sky.h"

#define IGNORE_MS 500
#define FPS 60                  // the game library's default step rate
#define SPEED 0.35f             // z units per second: a star crosses in ~3 s

static sky the_sky;

static void update(void *user)
{
    (void)user;
    sky_step(&the_sky, SPEED, 1.0f / FPS);
}

static void draw(void *user)
{
    (void)user;
    game_clear(0);
    for (int i = 0; i < SKY_STARS; i++) {
        sky_dot d;
        if (!sky_project(&the_sky.star[i], &d))
            continue;
        if (d.size == 1)
            game_pixel(d.x, d.y, d.color);
        else
            game_rect(d.x, d.y, d.size, d.size, d.color, true);
    }
}

static void event(const game_event *ev, void *user)
{
    (void)user;
    switch (ev->type) {
    case GAME_EV_QUIT:
        game_quit();
        break;
    case GAME_EV_KEY_DOWN:
    case GAME_EV_MOUSE_DOWN:
    case GAME_EV_MOUSE_MOVE:
    case GAME_EV_WHEEL:
        if (game_ticks() >= IGNORE_MS)
            game_quit();
        break;
    default:
        break;
    }
}

int main(int argc, char **argv)
{
    (void)argv;
    if (argc > 1) {
        fprintf(stderr, "usage: starfield\n");
        return 2;
    }
    if (game_open("Starfield", GAME_FULLSCREEN) < 0) {
        fprintf(stderr, "starfield: can't open the screen: %s\n", strerror(errno));
        return 1;
    }
    game_pointer(false);
    sky_init(&the_sky, game_ticks() * 2654435761u + 1);
    game_callbacks cb = { update, draw, event };
    int r = game_run(&cb, NULL);
    if (r < 0)
        fprintf(stderr, "starfield: game_run: %s\n", strerror(errno));
    game_close();
    return r < 0 ? 1 : 0;
}
