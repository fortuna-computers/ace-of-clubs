# Tutorial: Catch

We build a small game, Catch: a paddle at the bottom of the window catches
stars that fall from the top. Each catch scores a point; each miss costs a
life, and at 0 lives the game is over. Esc or the close box quits.

The tutorial has six steps. Each one adds a piece to the program, and the
code shown is only that piece (fragments, not complete programs). The whole
program is at the end, under [Example](#example). It uses only
[game.h](game-h.md), so read that page for the exact functions.

## Step 1: a window and a loop

Every game needs the same skeleton: open a window, give `game_run` three
callbacks, and close the window when the loop ends.

```c fragment
#include <game.h>

static void update(void *user)
{
    (void)user;
}

static void draw(void *user)
{
    (void)user;
    game_clear(0);
}

static void event(const game_event *ev, void *user)
{
    (void)user;
    if (ev->type == GAME_EV_QUIT)
        game_quit();
}

int main(void)
{
    if (game_open("Catch", 0) < 0)
        return 1;
    game_callbacks cb = { update, draw, event };
    int r = game_run(&cb, NULL);
    game_close();
    return r < 0 ? 1 : 0;
}
```

`game_run` calls `update` at a fixed rate (60 steps a second by default),
and calls `draw` after the steps that ran. The two are separate on purpose:
`update` changes the game's state and `draw` only shows it. A game's speed
then depends on its steps, not on how fast the frames go out: the paddle
below moves the same distance per step even when the computer is slow.

## Step 2: the paddle

The game's state is one struct, passed to every callback as `user`, so no
global variables are needed. The paddle is a filled rectangle that the
arrow keys move while they are held.

```c fragment
#define PADDLE_W 40
#define PADDLE_H 6
#define PADDLE_Y (GAME_H - 16)
#define PADDLE_STEP 3

typedef struct {
    int paddle_x;          // left edge of the paddle
} state;

static void update(void *user)
{
    state *s = user;
    if (game_key_down(GAME_KEY_LEFT))
        s->paddle_x -= PADDLE_STEP;
    if (game_key_down(GAME_KEY_RIGHT))
        s->paddle_x += PADDLE_STEP;
    if (s->paddle_x < 0)
        s->paddle_x = 0;
    if (s->paddle_x > GAME_W - PADDLE_W)
        s->paddle_x = GAME_W - PADDLE_W;
}

static void draw(void *user)
{
    state *s = user;
    game_clear(0);
    game_rect(s->paddle_x, PADDLE_Y, PADDLE_W, PADDLE_H, 15, true);
}
```

`game_rect` does not draw pixels: it adds one command to the frame, and the
graphics card draws it. Each frame starts from nothing. The card keeps no
picture from the last frame, so `draw` must draw everything the screen
should show, every time. That is why the game keeps its state in memory and
`draw` is a plain picture of that state.

`game_key_down` tells whether a key is held now, which suits movement. The
key events (`GAME_EV_KEY_DOWN`) are for one-time actions, like Enter.

## Step 3: falling stars

Stars are a small array of structs. `update` drops each star by its speed,
and a new star appears every 40 steps at a random x. A star that reaches the
paddle's row is caught when its x is over the paddle, and missed otherwise.
(Score and lives come in step 4; for now a miss just removes the star.)

```c fragment
#define MAX_STARS 8
#define SPAWN_EVERY 40         // steps between new stars
#define STAR_R 3

typedef struct {
    bool alive;
    int x, y;                  // center
    int speed;                 // pixels a step
} star;

typedef struct {
    int paddle_x;
    star stars[MAX_STARS];
    int timer;                 // steps until the next star
} state;

static void spawn(state *s)
{
    for (int i = 0; i < MAX_STARS; i++) {
        star *t = &s->stars[i];
        if (!t->alive) {
            t->alive = true;
            t->x = rand() % GAME_W;
            t->y = 0;
            t->speed = 1 + rand() % 3;
            return;
        }
    }
    // all slots are taken: this star is skipped
}

// In update(), after the paddle moves:
    if (++s->timer >= SPAWN_EVERY) {
        s->timer = 0;
        spawn(s);
    }
    for (int i = 0; i < MAX_STARS; i++) {
        star *t = &s->stars[i];
        if (!t->alive)
            continue;
        t->y += t->speed;
        if (t->y < PADDLE_Y)
            continue;
        t->alive = false;          // reached the paddle's row: caught or missed
    }

// In draw(), after the paddle:
    for (int i = 0; i < MAX_STARS; i++) {
        const star *t = &s->stars[i];
        if (t->alive)
            game_circle(t->x, t->y, STAR_R, 14, true);
    }
```

The loop checks `t->y < PADDLE_Y` before anything else, so a star is looked
at once, on the step it first reaches the paddle's row. Stars are not
removed from the array; `alive` says whether a slot is in use, so no memory
is allocated while the game runs.

## Step 4: score, lives and game over

The counts are drawn as text with `game_text` in the card's font 0. Catching
a star adds a point; missing one costs a life. At 0 lives the game stops and
Enter starts it again. Esc is handled in the `event` callback, where the key
is a one-time action.

```c fragment
#define LIVES_AT_START 3

typedef struct {
    int paddle_x;
    star stars[MAX_STARS];
    int timer;
    int score, lives;
} state;

static void reset(state *s)
{
    s->paddle_x = (GAME_W - PADDLE_W) / 2;
    for (int i = 0; i < MAX_STARS; i++)
        s->stars[i].alive = false;
    s->timer = 0;
    s->score = 0;
    s->lives = LIVES_AT_START;
}

// In update(): the star that reached the paddle's row
        if (t->x >= s->paddle_x && t->x < s->paddle_x + PADDLE_W)
            s->score++;
        else
            s->lives--;

// In update(): nothing moves once the game is over
    if (s->lives == 0)
        return;

// In draw(), after the stars:
    char line[32];
    snprintf(line, sizeof line, "score %d  lives %d", s->score, s->lives);
    game_text(4, 4, 0, 15, GAME_TRANSPARENT, line);
    if (s->lives == 0)
        game_text(62, 110, 0, 14, GAME_TRANSPARENT, "GAME OVER - Enter to restart");

// In event(): Enter restarts a game that is over
static void event(const game_event *ev, void *user)
{
    state *s = user;
    if (ev->type == GAME_EV_QUIT
        || (ev->type == GAME_EV_KEY_DOWN && ev->key == GAME_KEY_ESCAPE)) {
        game_quit();
    } else if (ev->type == GAME_EV_KEY_DOWN && ev->key == GAME_KEY_ENTER
               && s->lives == 0) {
        reset(s);
    }
}
```

`game_text` takes UTF-8 and a font slot; `GAME_TRANSPARENT` as the
background leaves what is behind the text. `reset` is also called once
at the start, so every game starts from the same state.

## Step 5: a sprite instead of the circle

A circle is a few bytes per frame, but a picture is better drawn from an
image: a sprite. Images live on the graphics card, in slots. The game sends
each image once, and drawing it later costs only a few bytes per star.

An image is an FVB file (the card's format). This one is 8x8 pixels, in
the uncompressed format: a 9-byte header, then 4 bits a pixel, the left
pixel in the high half of each byte, each row padded to whole bytes.
Color 0 is transparent, so the star's corners show what is behind them.

```c fragment
static const uint8_t star_fvb[9 + 32] = {
    'F', 'B', 1, 8, 0, 8, 0, 0, 0,     // version 1, 8x8, transparent 0, raw
    0x00, 0x0E, 0xE0, 0x00,
    0x00, 0xEE, 0xEE, 0x00,
    0x0E, 0xEE, 0xEE, 0xE0,
    0xEE, 0xEE, 0xEE, 0xEE,
    0xEE, 0xEE, 0xEE, 0xEE,
    0x0E, 0xEE, 0xEE, 0xE0,
    0x00, 0xEE, 0xEE, 0x00,
    0x00, 0x0E, 0xE0, 0x00,
};

// In main(), after game_open():
    state s;
    s.img = game_image_upload(star_fvb, sizeof star_fvb);
    if (s.img < 0) {
        game_close();
        return 1;
    }

// In draw(), instead of game_circle (the sprite's center is at (x, y)):
            game_image(t->x - 4, t->y - 4, s->img);
```

`game_image_upload` returns a handle, and `game_image` draws it with its top
left corner at the given point. The library keeps a copy of the file, so
when the card loses its slots (kshell takes the screen, for example) the
library uploads the image again without the game doing anything.

## Step 6: sound

A catch and a miss deserve a sound. `game_sfx_play` starts a synthesized
effect: a wave (square, sine, triangle or noise), a level from 0 to 100, a
pitch in Hz and a length in ms. Giving `hz_end` makes the pitch slide from
`hz` to `hz_end` over the length. The library's audio thread does the sliding,
so the game just plays the effect and forgets it.

```c fragment
// A catch: a short square blip sliding up.
// A miss: a longer triangle sliding down.
static void sound_catch(void)
{
    game_sfx sfx = { .wave = ACE_SYNTH_SQUARE, .level = 60,
                     .hz = 660, .hz_end = 1320, .ms = 60 };
    game_sfx_play(&sfx);
}

static void sound_miss(void)
{
    game_sfx sfx = { .wave = ACE_SYNTH_TRIANGLE, .level = 80,
                     .hz = 440, .hz_end = 110, .ms = 300 };
    game_sfx_play(&sfx);
}

// In update(), where the star is scored:
        if (t->x >= s->paddle_x && t->x < s->paddle_x + PADDLE_W) {
            s->score++;
            sound_catch();
        } else {
            s->lives--;
            sound_miss();
        }
```

A game can have music too, written in MML (a text of notes, see
[Sound](audio.md)). This is a short looping tune: a melody and a bass.
Start it once after `game_open`, and stop it when the game is over:

```c fragment
// Two voices, 4 bars at 132 beats a minute.
static const char *TUNE =
    "t132 v60 o5 [c8 e8 g8 e8 f8 a8 g4]2 [d8 f8 a8 f8 g8 b8 >c4]2;"
    "w2 v90 o3 [c4 g4 c4 g4 f4 c4 g4 g4]2";

game_music_mml(TUNE, true);     // after game_open
game_music_stop();              // on game over
```

The effects need no setup. If there is no sound hardware, `game_sfx_play`
returns -1 and the game goes on silent. See [Sound](audio.md) for the other
calls.

## Example

The whole program, with the six steps together. `make examples-test`
compiles it with the SDK.

```c
#include <game.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

#define PADDLE_W 40
#define PADDLE_H 6
#define PADDLE_Y (GAME_H - 16)
#define PADDLE_STEP 3
#define MAX_STARS 8
#define SPAWN_EVERY 40          // steps between new stars
#define LIVES_AT_START 3

// The star picture: an 8x8 FVB file, color 0 transparent.
static const uint8_t star_fvb[9 + 32] = {
    'F', 'B', 1, 8, 0, 8, 0, 0, 0,     // version 1, 8x8, transparent 0, raw
    0x00, 0x0E, 0xE0, 0x00,
    0x00, 0xEE, 0xEE, 0x00,
    0x0E, 0xEE, 0xEE, 0xE0,
    0xEE, 0xEE, 0xEE, 0xEE,
    0xEE, 0xEE, 0xEE, 0xEE,
    0x0E, 0xEE, 0xEE, 0xE0,
    0x00, 0xEE, 0xEE, 0x00,
    0x00, 0x0E, 0xE0, 0x00,
};

typedef struct {
    bool alive;
    int x, y;                  // center
    int speed;                 // pixels a step
} star;

typedef struct {
    int paddle_x;              // left edge of the paddle
    star stars[MAX_STARS];
    int timer;                 // steps until the next star
    int score, lives;
    int img;                   // the star picture on the card
} state;

static void reset(state *s)
{
    s->paddle_x = (GAME_W - PADDLE_W) / 2;
    for (int i = 0; i < MAX_STARS; i++)
        s->stars[i].alive = false;
    s->timer = 0;
    s->score = 0;
    s->lives = LIVES_AT_START;
}

static void spawn(state *s)
{
    for (int i = 0; i < MAX_STARS; i++) {
        star *t = &s->stars[i];
        if (!t->alive) {
            t->alive = true;
            t->x = rand() % GAME_W;
            t->y = 0;
            t->speed = 1 + rand() % 3;
            return;
        }
    }
    // all slots are taken: this star is skipped
}

// A catch: a short square blip sliding up.
// A miss: a longer triangle sliding down.
static void sound_catch(void)
{
    game_sfx sfx = { .wave = ACE_SYNTH_SQUARE, .level = 60,
                     .hz = 660, .hz_end = 1320, .ms = 60 };
    game_sfx_play(&sfx);
}

static void sound_miss(void)
{
    game_sfx sfx = { .wave = ACE_SYNTH_TRIANGLE, .level = 80,
                     .hz = 440, .hz_end = 110, .ms = 300 };
    game_sfx_play(&sfx);
}

static void update(void *user)
{
    state *s = user;
    if (s->lives == 0)
        return;

    if (game_key_down(GAME_KEY_LEFT))
        s->paddle_x -= PADDLE_STEP;
    if (game_key_down(GAME_KEY_RIGHT))
        s->paddle_x += PADDLE_STEP;
    if (s->paddle_x < 0)
        s->paddle_x = 0;
    if (s->paddle_x > GAME_W - PADDLE_W)
        s->paddle_x = GAME_W - PADDLE_W;

    if (++s->timer >= SPAWN_EVERY) {
        s->timer = 0;
        spawn(s);
    }
    for (int i = 0; i < MAX_STARS; i++) {
        star *t = &s->stars[i];
        if (!t->alive)
            continue;
        t->y += t->speed;
        if (t->y < PADDLE_Y)
            continue;
        t->alive = false;
        if (t->x >= s->paddle_x && t->x < s->paddle_x + PADDLE_W) {
            s->score++;
            sound_catch();
        } else {
            s->lives--;
            sound_miss();
        }
    }
}

static void draw(void *user)
{
    state *s = user;
    game_clear(0);
    game_rect(s->paddle_x, PADDLE_Y, PADDLE_W, PADDLE_H, 15, true);
    for (int i = 0; i < MAX_STARS; i++) {
        const star *t = &s->stars[i];
        if (t->alive)
            game_image(t->x - 4, t->y - 4, s->img);
    }
    char line[32];
    snprintf(line, sizeof line, "score %d  lives %d", s->score, s->lives);
    game_text(4, 4, 0, 15, GAME_TRANSPARENT, line);
    if (s->lives == 0)
        game_text(62, 110, 0, 14, GAME_TRANSPARENT, "GAME OVER - Enter to restart");
}

static void event(const game_event *ev, void *user)
{
    state *s = user;
    if (ev->type == GAME_EV_QUIT
        || (ev->type == GAME_EV_KEY_DOWN && ev->key == GAME_KEY_ESCAPE)) {
        game_quit();
    } else if (ev->type == GAME_EV_KEY_DOWN && ev->key == GAME_KEY_ENTER
               && s->lives == 0) {
        reset(s);
    }
}

int main(void)
{
    state s;
    if (game_open("Catch", 0) < 0)
        return 1;
    s.img = game_image_upload(star_fvb, sizeof star_fvb);
    if (s.img < 0) {
        game_close();
        return 1;
    }
    srand(game_ticks());
    reset(&s);
    game_callbacks cb = { update, draw, event };
    int r = game_run(&cb, &s);
    game_close();
    return r < 0 ? 1 : 0;
}
```
