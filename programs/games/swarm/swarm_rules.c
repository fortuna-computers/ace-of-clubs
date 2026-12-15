#include "swarm_rules.h"

#include <string.h>

#define DIVE_EVERY 180          // steps (3 s)
#define FIRE_EVERY 90           // steps (1.5 s)
#define SIDE_AMP 22             // the dive's sine swing, pixels
#define INVUL_STEPS 60
#define EXPL_STEPS 10
#define EXTRA_AT 5000

// sin(2 pi i / 16) * 100: the dive's sideways swing (programs have no libm).
static const int sin16[16] = { 0, 38, 71, 92, 100, 92, 71, 38, 0, -38, -71, -92, -100, -92, -71, -38 };

static uint32_t rnd(swarm_t *s)
{
    uint32_t x = s->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return s->rng = x;
}

int swarm_kind(int row)
{
    return row == 0 ? 0 : row <= 2 ? 1 : 2;
}

int swarm_points(int kind)
{
    return kind == 0 ? 30 : kind == 1 ? 20 : 10;
}

int swarm_speed(const swarm_t *s)
{
    int v = 4 - s->killed / 8;
    return v < 1 ? 1 : v;
}

sw_pt swarm_slot(const swarm_t *s, int row, int col)
{
    return (sw_pt){ s->form_x + col * SW_PITCH_X, s->form_y + row * SW_PITCH_Y };
}

static void start_wave(swarm_t *s)
{
    memset(s->alive, true, sizeof s->alive);
    s->form_x = (SW_W - ((SW_COLS - 1) * SW_PITCH_X + SW_AW)) / 2;
    int down = 6 * (s->wave - 1);
    s->form_y = 30 + (down > 30 ? 30 : down);
    s->dir = 1;
    s->fcount = 0;
    s->moves = 0;
    s->killed = 0;
    s->dv.active = false;
    s->dive_timer = DIVE_EVERY;
    s->fire_timer = FIRE_EVERY;
    s->shot_on = false;
    s->n_eshots = 0;
}

void swarm_init(swarm_t *s, uint32_t seed)
{
    memset(s, 0, sizeof *s);
    s->rng = seed ? seed : 1;
    s->lives = 3;
    s->wave = 1;
    s->px = (SW_W - SW_PW) / 2;
    start_wave(s);
}

unsigned swarm_events(swarm_t *s)
{
    unsigned e = s->events;
    s->events = 0;
    return e;
}

static bool overlap(int ax, int ay, int aw, int ah, int bx, int by, int bw, int bh)
{
    return ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah;
}

static void add_expl(swarm_t *s, int x, int y)
{
    for (int i = 0; i < SW_MAX_EXPL; i++)
        if (s->expl[i].t <= 0) {
            s->expl[i] = (sw_expl){ x, y, EXPL_STEPS };
            return;
        }
}

static void add_score(swarm_t *s, int pts)
{
    s->score += pts;
    if (!s->extra_given && s->score >= EXTRA_AT) {
        s->extra_given = true;
        s->lives++;
        s->events |= SW_EV_EXTRA;
    }
}

// The bottom-most alive alien of a column that is not diving; -1 if none.
static int bottom_of(const swarm_t *s, int col)
{
    for (int r = SW_ROWS - 1; r >= 0; r--)
        if (s->alive[r][col] && !(s->dv.active && !s->dv.returning && s->dv.row == r && s->dv.col == col))
            return r;
    return -1;
}

// A random column's bottom-most alien, trying the columns round from a random start.
static bool pick_shooter(swarm_t *s, int *row, int *col)
{
    int c0 = (int)(rnd(s) % SW_COLS);
    for (int i = 0; i < SW_COLS; i++) {
        int c = (c0 + i) % SW_COLS;
        int r = bottom_of(s, c);
        if (r >= 0 && !(s->dv.active && s->dv.row == r && s->dv.col == c)) {
            *row = r;
            *col = c;
            return true;
        }
    }
    return false;
}

static void enemy_shot(swarm_t *s, int x, int y)
{
    if (s->n_eshots >= SW_MAX_ESHOTS)
        return;
    s->eshot[s->n_eshots++] = (sw_pt){ x, y };
}

static void kill_alien(swarm_t *s, int row, int col, int x, int y, bool diver)
{
    int kind = swarm_kind(row);
    s->alive[row][col] = false;
    s->killed++;
    s->hit_kind = kind;
    s->events |= SW_EV_ALIEN_HIT;
    add_expl(s, x, y);
    add_score(s, swarm_points(kind) * (diver ? 2 : 1));
}

static void player_hit(swarm_t *s)
{
    if (s->invul > 0)
        return;
    add_expl(s, s->px, SW_PY);
    s->events |= SW_EV_PLAYER_HIT;
    s->n_eshots = 0;
    s->shot_on = false;
    s->invul = INVUL_STEPS;
    if (--s->lives <= 0) {
        s->lives = 0;
        s->over = true;
        s->events |= SW_EV_OVER;
    }
}

static void move_formation(swarm_t *s)
{
    if (++s->fcount < swarm_speed(s))
        return;
    s->fcount = 0;
    s->form_x += s->dir;
    s->moves++;
    if (s->moves % SW_BEAT_MOVES == 0)
        s->events |= SW_EV_STEP;
    int lo = SW_COLS, hi = -1;
    for (int c = 0; c < SW_COLS; c++)
        for (int r = 0; r < SW_ROWS; r++)
            if (s->alive[r][c]) {
                if (c < lo) lo = c;
                if (c > hi) hi = c;
            }
    if (hi < 0)
        return;
    int left = s->form_x + lo * SW_PITCH_X, right = s->form_x + hi * SW_PITCH_X + SW_AW;
    if ((s->dir > 0 && right >= SW_W) || (s->dir < 0 && left <= 0)) {
        s->dir = -s->dir;
        s->form_y += 6;
    }
}

static void start_dive(swarm_t *s)
{
    int c0 = (int)(rnd(s) % SW_COLS);
    for (int i = 0; i < SW_COLS; i++) {
        int c = (c0 + i) % SW_COLS;
        int r = bottom_of(s, c);
        if (r < 0)
            continue;
        sw_pt p = swarm_slot(s, r, c);
        s->dv.active = true;
        s->dv.returning = false;
        s->dv.row = r;
        s->dv.col = c;
        s->dv.t = 0;
        s->dv.n = (SW_H - p.y) / 2;
        s->dv.x0 = p.x;
        s->dv.tx = s->px;
        s->dv.fired = false;
        s->dv.x = p.x;
        s->dv.y = p.y;
        s->events |= SW_EV_DIVE_START;
        s->dive_timer = DIVE_EVERY;
        return;
    }
}

static void update_diver(swarm_t *s)
{
    if (!s->dv.active) {
        if (--s->dive_timer <= 0)
            start_dive(s);
        return;
    }
    if (s->dv.returning) {
        sw_pt p = swarm_slot(s, s->dv.row, s->dv.col);
        s->dv.t++;
        s->dv.x = p.x;
        s->dv.y = -SW_AH + 2 * s->dv.t;
        if (s->dv.y >= p.y)
            s->dv.active = false;       // back in its slot (the dive's end was reported on leaving)
        return;
    }
    int t = ++s->dv.t, n = s->dv.n > 0 ? s->dv.n : 1;
    sw_pt p = swarm_slot(s, s->dv.row, s->dv.col);
    s->dv.y = p.y + 2 * t;
    s->dv.x = s->dv.x0 + (s->dv.tx - s->dv.x0) * t / n + SIDE_AMP * sin16[(t / 4) % 16] / 100;
    if (!s->dv.fired && t >= n / 3) {
        s->dv.fired = true;
        enemy_shot(s, s->dv.x + SW_AW / 2 - 1, s->dv.y + SW_AH);
    }
    if (s->dv.y >= SW_H) {
        s->events |= SW_EV_DIVE_END;
        s->dv.returning = true;
        s->dv.t = 0;
        s->dv.y = -SW_AH;
    } else if (overlap(s->dv.x, s->dv.y, SW_AW, SW_AH, s->px, SW_PY, SW_PW, SW_PH) && s->invul == 0) {
        sw_pt q = { s->dv.x, s->dv.y };
        s->dv.active = false;
        s->alive[s->dv.row][s->dv.col] = false;     // it crashes: no points
        s->killed++;
        add_expl(s, q.x, q.y);
        s->events |= SW_EV_DIVE_END;
        player_hit(s);
    }
}

static void update_player_shot(swarm_t *s)
{
    if (!s->shot_on)
        return;
    s->shot_y -= 4;
    if (s->shot_y < -6) {
        s->shot_on = false;
        return;
    }
    if (s->dv.active && !s->dv.returning
        && overlap(s->shot_x, s->shot_y, 2, 6, s->dv.x, s->dv.y, SW_AW, SW_AH)) {
        s->shot_on = false;
        int r = s->dv.row, c = s->dv.col, x = s->dv.x, y = s->dv.y;
        s->dv.active = false;
        kill_alien(s, r, c, x, y, true);
        s->events |= SW_EV_DIVE_END;
        return;
    }
    for (int r = SW_ROWS - 1; r >= 0; r--)
        for (int c = 0; c < SW_COLS; c++) {
            if (!s->alive[r][c] || (s->dv.active && !s->dv.returning && s->dv.row == r && s->dv.col == c))
                continue;
            if (s->dv.active && s->dv.returning && s->dv.row == r && s->dv.col == c)
                continue;       // not in its slot yet
            sw_pt p = swarm_slot(s, r, c);
            if (overlap(s->shot_x, s->shot_y, 2, 6, p.x, p.y, SW_AW, SW_AH)) {
                s->shot_on = false;
                kill_alien(s, r, c, p.x, p.y, false);
                return;
            }
        }
}

static void update_enemy_shots(swarm_t *s)
{
    int keep = 0;
    for (int i = 0; i < s->n_eshots; i++) {
        sw_pt p = s->eshot[i];
        p.y += 2;
        if (overlap(p.x, p.y, 2, 6, s->px, SW_PY, SW_PW, SW_PH) && s->invul == 0) {
            player_hit(s);
            return;                     // player_hit cleared the shots
        }
        if (p.y < SW_H)
            s->eshot[keep++] = p;
    }
    s->n_eshots = keep;
}

static bool formation_empty(const swarm_t *s)
{
    for (int r = 0; r < SW_ROWS; r++)
        for (int c = 0; c < SW_COLS; c++)
            if (s->alive[r][c])
                return false;
    return true;
}

static bool formation_too_low(const swarm_t *s)
{
    for (int r = SW_ROWS - 1; r >= 0; r--)
        for (int c = 0; c < SW_COLS; c++)
            if (s->alive[r][c] && !(s->dv.active && s->dv.row == r && s->dv.col == c)
                && swarm_slot(s, r, c).y + SW_AH >= SW_LOSE_Y)
                return true;
    return false;
}

void swarm_tick(swarm_t *s, int move, bool fire)
{
    if (s->over)
        return;
    for (int i = 0; i < SW_MAX_EXPL; i++)
        if (s->expl[i].t > 0)
            s->expl[i].t--;
    if (s->invul > 0)
        s->invul--;

    s->px += 2 * (move > 0 ? 1 : move < 0 ? -1 : 0);
    if (s->px < 0) s->px = 0;
    if (s->px > SW_W - SW_PW) s->px = SW_W - SW_PW;
    if (fire && !s->shot_on) {
        s->shot_on = true;
        s->shot_x = s->px + SW_PW / 2 - 1;
        s->shot_y = SW_PY - 6;
        s->events |= SW_EV_SHOT;
    }

    update_player_shot(s);
    move_formation(s);
    update_diver(s);

    if (--s->fire_timer <= 0) {
        s->fire_timer = FIRE_EVERY;
        int r, c;
        if (pick_shooter(s, &r, &c)) {
            sw_pt p = swarm_slot(s, r, c);
            enemy_shot(s, p.x + SW_AW / 2 - 1, p.y + SW_AH);
        }
    }
    update_enemy_shots(s);

    if (s->over)
        return;
    if (formation_too_low(s)) {
        s->over = true;
        s->events |= SW_EV_OVER;
        return;
    }
    if (formation_empty(s) && !s->dv.active) {
        s->wave++;
        start_wave(s);
        s->events |= SW_EV_WAVE;
    }
}
