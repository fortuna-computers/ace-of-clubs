// Host tests of the starfield's star model (task 9.29a): starfield_sky.c.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../starfield_sky.h"

static void test_same_seed_same_frame(void)
{
    sky a, b, c;
    sky_init(&a, 7);
    sky_init(&b, 7);
    sky_init(&c, 8);
    for (int i = 0; i < 100; i++) {
        sky_step(&a, 0.35f, 1.0f / 60);
        sky_step(&b, 0.35f, 1.0f / 60);
    }
    assert(memcmp(&a, &b, sizeof a) == 0);
    sky_step(&c, 0.35f, 1.0f / 60);
    assert(memcmp(&a, &c, sizeof a) != 0);
}

static void test_reborn_past_edge_and_near(void)
{
    sky s;
    sky_init(&s, 1);
    // x = 0.9 at z = 0.5 projects to 160 + 288: off the screen.
    s.star[0] = (sky_star){ 0.9f, 0.0f, 0.5f };
    // z too close.
    s.star[1] = (sky_star){ 0.0f, 0.0f, 0.021f };
    sky_step(&s, 0.35f, 1.0f / 60);
    assert(s.star[0].z == 1.0f);
    assert(s.star[1].z == 1.0f);
    for (int i = 0; i < SKY_STARS; i++)
        assert(s.star[i].x >= -1 && s.star[i].x < 1 && s.star[i].z > 0 && s.star[i].z <= 1);
}

static void test_color_and_size(void)
{
    sky_dot d;
    assert(sky_project(&(sky_star){ 0.1f, 0.1f, 0.9f }, &d) && d.color == 1 && d.size == 1);
    assert(sky_project(&(sky_star){ 0.1f, 0.1f, 0.5f }, &d) && d.color == 7 && d.size == 1);
    assert(sky_project(&(sky_star){ 0.1f, 0.1f, 0.3f }, &d) && d.color == 15 && d.size == 1);
    assert(sky_project(&(sky_star){ 0.01f, 0.01f, 0.1f }, &d) && d.color == 15 && d.size == 2);
    assert(!sky_project(&(sky_star){ 0.0f, 0.0f, 0.02f }, &d));
    assert(!sky_project(&(sky_star){ -1.0f, 0.0f, 0.5f }, &d));
}

static void test_never_outside(void)
{
    sky s;
    sky_init(&s, 99);
    for (int step = 0; step < 2000; step++) {
        sky_step(&s, 0.9f, 1.0f / 30);
        for (int i = 0; i < SKY_STARS; i++) {
            sky_dot d;
            if (!sky_project(&s.star[i], &d))
                continue;
            assert(d.x >= 0 && d.y >= 0 && d.x + d.size <= SKY_W && d.y + d.size <= SKY_H);
        }
    }
}

int main(void)
{
    test_same_seed_same_frame();
    test_reborn_past_edge_and_near();
    test_color_and_size();
    test_never_outside();
    puts("starfield: ok");
    return 0;
}
