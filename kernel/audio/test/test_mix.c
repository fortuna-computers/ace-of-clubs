// Host unit tests for the mixer's arithmetic. Run with `make test` in kernel/.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include "mix.h"

#define N 256

static int32_t acc[2 * N];
static int16_t out[2 * N];

static void fill_all(int32_t v)
{
    for (int i = 0; i < 2 * N; i++) acc[i] = v;
}

// One block at volume v from a fresh state already at that volume.
static bool block_at(mix_state_t *s, int v, int32_t sample)
{
    fill_all(sample);
    return mix_block(s, acc, out, N, mix_volume_gain(v));
}

static void settled(mix_state_t *s, int v)
{
    mix_init(s);
    s->gain_q16 = mix_volume_gain(v);
}

static void test_sum_at_full_volume(void)
{
    mix_state_t s;
    settled(&s, 100);
    fill_all(10000);
    for (int i = 0; i < 2 * N; i++) acc[i] += 10000;   // two sources
    assert(!mix_block(&s, acc, out, N, mix_volume_gain(100)));
    for (int i = 0; i < 2 * N; i++) assert(out[i] == 20000);
}

static void test_volume_zero_and_hundred(void)
{
    mix_state_t s;
    settled(&s, 0);
    assert(!block_at(&s, 0, 12345));
    for (int i = 0; i < 2 * N; i++) assert(out[i] == 0);
    settled(&s, 100);
    block_at(&s, 100, -12345);
    for (int i = 0; i < 2 * N; i++) assert(abs(out[i] + 12345) <= 1);
}

static void test_volume_50_is_a_quarter(void)
{
    mix_state_t s;
    settled(&s, 50);
    block_at(&s, 50, 20000);
    for (int i = 0; i < 2 * N; i++) assert(abs(out[i] - 5000) <= 1);
}

static void test_ramp_is_monotonic_then_silent(void)
{
    mix_state_t s;
    settled(&s, 100);
    block_at(&s, 0, 10000);
    for (int i = 1; i < N; i++) assert(out[2 * i] <= out[2 * (i - 1)]);
    assert(out[0] > out[2 * (N - 1)] && out[2 * (N - 1)] == 0);
    block_at(&s, 0, 10000);
    for (int i = 0; i < 2 * N; i++) assert(out[i] == 0);
}

static void test_limiter_and_release(void)
{
    mix_state_t s;
    settled(&s, 100);
    assert(block_at(&s, 100, 2 * 32767));
    for (int i = 0; i < 2 * N; i++) assert(out[i] >= -32767 && out[i] <= 32767);
    int blocks = 0;
    while (s.lim_q16 < MIX_UNITY && blocks < 100) {
        block_at(&s, 100, 100);
        blocks++;
    }
    assert(blocks >= 17 && blocks <= 36);
    assert(!block_at(&s, 100, 100));
}

static void test_negative_peak_clamped(void)
{
    mix_state_t s;
    settled(&s, 100);
    block_at(&s, 100, -40000);
    for (int i = 0; i < 2 * N; i++) assert(out[i] >= -32767);
    assert(out[2 * N - 1] <= -32760);   // limited to just under full scale
}

static bool active(int32_t *a, size_t n) { (void)a; (void)n; return true; }
static bool idle(int32_t *a, size_t n) { (void)a; (void)n; return false; }
static bool adds(int32_t *a, size_t n)
{
    for (size_t i = 0; i < 2 * n; i++) a[i] += 7;
    return true;
}

static void test_sources(void)
{
    fill_all(99);
    assert(!mix_sources(NULL, 0, acc, N));
    for (int i = 0; i < 2 * N; i++) assert(acc[i] == 0);
    mix_fill_fn one[] = { idle, active };
    assert(mix_sources(one, 2, acc, N));
    mix_fill_fn none[] = { idle, idle };
    assert(!mix_sources(none, 2, acc, N));
    mix_fill_fn two[] = { adds, adds };
    assert(mix_sources(two, 2, acc, N) && acc[0] == 14 && acc[2 * N - 1] == 14);
}

static void test_parse_volume(void)
{
    assert(mix_parse_volume("0") == 0);
    assert(mix_parse_volume("100") == 100);
    assert(mix_parse_volume("50\n") == 50);
    assert(mix_parse_volume("101") == -1);
    assert(mix_parse_volume("-1") == -1);
    assert(mix_parse_volume("") == -1);
    assert(mix_parse_volume("5x") == -1);
    assert(mix_parse_volume("50\n\n") == -1);
}

int main(void)
{
    test_sum_at_full_volume();
    test_volume_zero_and_hundred();
    test_volume_50_is_a_quarter();
    test_ramp_is_monotonic_then_silent();
    test_limiter_and_release();
    test_negative_peak_clamped();
    test_sources();
    test_parse_volume();
    puts("test_mix: ok");
    return 0;
}
