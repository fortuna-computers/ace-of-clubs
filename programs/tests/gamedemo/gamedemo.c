// gamedemo: the game library (sdk/game, task 9.17a) by hand. A 16x16 sprite
// with 4 frames is built in code (one 64x16 FVB image); N of them bounce
// around (gamedemo [-f] [-n N], default 20), drawn as sub-regions of the sheet,
// some flipped; the arrows move a player sprite; the fps is in a corner.
// Esc or the close box quits. -f: full screen (Ctrl+Alt+Backspace leaves).
#include <game.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FRAMES 4
#define SIZE 16
#define MAX_SPRITES 200

typedef struct {
    int x, y, dx, dy, frame;
} sprite;

typedef struct {
    int sheet;
    int n;
    sprite s[MAX_SPRITES];
    int px, py;
    int ticks;
} demo;

// The sheet: 4 frames of a ball with a spot that goes round. Transparent 0.
static uint8_t sheet_fvb[9 + FRAMES * SIZE / 2 * SIZE];

static void put(int x, int y, uint8_t c)
{
    uint8_t *p = &sheet_fvb[9 + y * (FRAMES * SIZE / 2) + x / 2];
    if (x % 2 == 0)
        *p = (uint8_t)((*p & 0x0F) | c << 4);
    else
        *p = (uint8_t)((*p & 0xF0) | c);
}

static void build_sheet(void)
{
    static const uint8_t header[9] = { 'F', 'B', 1, FRAMES * SIZE, 0, SIZE, 0, 0, 0 };
    memcpy(sheet_fvb, header, sizeof header);
    static const int spot[FRAMES][2] = { { 4, 4 }, { 10, 4 }, { 10, 10 }, { 4, 10 } };
    for (int f = 0; f < FRAMES; f++) {
        for (int y = 0; y < SIZE; y++) {
            for (int x = 0; x < SIZE; x++) {
                int dx = 2 * x - 15, dy = 2 * y - 15;
                uint8_t c = 0;
                if (dx * dx + dy * dy <= 15 * 15)
                    c = 12;   // the ball
                int sx = x - spot[f][0], sy = y - spot[f][1];
                if (c && sx >= 0 && sx < 3 && sy >= 0 && sy < 3)
                    c = 15;   // the spot
                put(f * SIZE + x, y, c);
            }
        }
    }
}

static void update(void *user)
{
    demo *d = user;
    d->ticks++;
    for (int i = 0; i < d->n; i++) {
        sprite *s = &d->s[i];
        s->x += s->dx;
        s->y += s->dy;
        if (s->x < 0 || s->x > GAME_W - SIZE)
            s->dx = -s->dx;
        if (s->y < 0 || s->y > GAME_H - SIZE)
            s->dy = -s->dy;
        if (d->ticks % 8 == 0)
            s->frame = (s->frame + 1) % FRAMES;
    }
    if (game_key_down(GAME_KEY_LEFT) && d->px > 0)
        d->px -= 2;
    if (game_key_down(GAME_KEY_RIGHT) && d->px < GAME_W - SIZE)
        d->px += 2;
    if (game_key_down(GAME_KEY_UP) && d->py > 0)
        d->py -= 2;
    if (game_key_down(GAME_KEY_DOWN) && d->py < GAME_H - SIZE)
        d->py += 2;
}

static void draw(void *user)
{
    demo *d = user;
    game_clear(1);
    for (int i = 0; i < d->n; i++) {
        const sprite *s = &d->s[i];
        game_image_ex(s->x, s->y, d->sheet, s->frame * SIZE, 0, SIZE, SIZE,
                      i % 3 == 0 ? GAME_FLIP_H : 0);
    }
    game_rect(d->px - 1, d->py - 1, SIZE + 2, SIZE + 2, 14, false);
    game_image_ex(d->px, d->py, d->sheet, 0, 0, SIZE, SIZE, GAME_ROT_90);
    char fps[16];
    snprintf(fps, sizeof fps, "%d fps", game_fps());
    game_text(4, 4, 0, 15, 0, fps);
    game_text(4, GAME_H - 12, 0, 15, GAME_TRANSPARENT, "Ctrl+Enter: full screen");
}

static void event(const game_event *ev, void *user)
{
    (void)user;
    if (ev->type == GAME_EV_QUIT || (ev->type == GAME_EV_KEY_DOWN && ev->key == GAME_KEY_ESCAPE))
        game_quit();
}

int main(int argc, char **argv)
{
    static demo d = { .n = 20, .px = GAME_W / 2, .py = GAME_H / 2 };
    unsigned flags = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-n") == 0 && i + 1 < argc) {
            d.n = atoi(argv[++i]);
        } else if (strcmp(argv[i], "-f") == 0) {
            flags = GAME_FULLSCREEN;
        } else {
            fprintf(stderr, "usage: gamedemo [-f] [-n N]\n");
            return 2;
        }
    }
    if (d.n < 0 || d.n > MAX_SPRITES) {
        fprintf(stderr, "gamedemo: N is 0-%d\n", MAX_SPRITES);
        return 2;
    }
    if (game_open("gamedemo", flags) < 0) {
        perror("gamedemo: game_open");
        return 1;
    }
    build_sheet();
    d.sheet = game_image_upload(sheet_fvb, sizeof sheet_fvb);
    if (d.sheet < 0) {
        perror("gamedemo: the sprite sheet");
        game_close();
        return 1;
    }
    srand(game_ticks() + 1);
    for (int i = 0; i < d.n; i++) {
        d.s[i] = (sprite){ rand() % (GAME_W - SIZE), rand() % (GAME_H - SIZE),
                           rand() % 2 ? 1 : -1, rand() % 2 ? 2 : -2, i % FRAMES };
    }
    game_callbacks cb = { update, draw, event };
    int r = game_run(&cb, &d);
    if (r < 0)
        perror("gamedemo: game_run");
    game_close();
    return r < 0 ? 1 : 0;
}
