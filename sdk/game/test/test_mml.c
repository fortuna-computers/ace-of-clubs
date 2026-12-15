// Host tests for the game library's MML parser (task 9.17h2).
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "game_mml.h"

static int checks, failures;

#define CHECK(cond) do {                                                      \
        checks++;                                                             \
        if (!(cond)) {                                                        \
            failures++;                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
        }                                                                     \
    } while (0)

static mml_tune T;
static char err[128];

static int parse(const char *s)
{
    mml_free(&T);
    return mml_parse(s, &T, err, sizeof err);
}

static int bad(const char *s, const char *msg)     // fails with EINVAL and the message
{
    int r = parse(s);
    int ok = r == -1 && errno == EINVAL && strstr(err, msg) != NULL;
    if (!ok)
        fprintf(stderr, "  \"%s\": r=%d errno=%d err=\"%s\" (wanted \"%s\")\n", s, r, errno, err, msg);
    return ok;
}

static int ons(int v)
{
    int c = 0;
    for (int i = 0; i < T.v[v].n; i++)
        c += T.v[v].ev[i].on;
    return c;
}

static void test_basic(void)
{
    CHECK(parse("t120 c4") == 0);
    CHECK(T.nvoices == 1 && T.v[0].n == 2);
    CHECK(T.v[0].ev[0].on && T.v[0].ev[0].at_us == 0);
    CHECK(fabs((double)T.v[0].ev[0].hz - 261.63) < 0.6);
    CHECK(!T.v[0].ev[1].on && T.v[0].ev[1].at_us == 437500);
    CHECK(T.end_us == 500000);
    CHECK(T.v[0].ev[0].level == 80 && T.v[0].ev[0].wave == 0 && !T.v[0].ev[0].has_env);
    CHECK(parse("a") == 0 && T.v[0].ev[0].hz == 440);
    CHECK(parse("o5a") == 0 && T.v[0].ev[0].hz == 880);
    CHECK(parse("c+") == 0 && parse("c#") == 0);
    uint32_t cs = T.v[0].ev[0].hz;
    CHECK(parse("d-") == 0 && T.v[0].ev[0].hz == cs);
    CHECK(parse("o0 c") == 0 && T.v[0].ev[0].hz == 20);       // clamped to the synth's minimum
}

static void test_lengths(void)
{
    CHECK(parse("c4. d") == 0);
    CHECK(T.v[0].ev[2].at_us == 750000);                      // dotted quarter at 120
    CHECK(parse("l8 c d") == 0 && T.v[0].ev[2].at_us == 250000);
    CHECK(parse("l8. c d") == 0 && T.v[0].ev[2].at_us == 375000);
    CHECK(parse("r2 c") == 0 && T.v[0].n == 2 && T.v[0].ev[0].at_us == 1000000);
    CHECK(parse("t60 c4") == 0 && T.end_us == 1000000);
    CHECK(parse("c64.... ") == 0);
}

static void test_octaves(void)
{
    CHECK(parse(">c <<c") == 0);
    CHECK(T.v[0].ev[0].hz == 523 && T.v[0].ev[2].hz == 131);
    CHECK(parse("o8 c >") == -1 && errno == EINVAL);
    CHECK(bad("o9 c", "bad octave 9"));
    CHECK(bad("<<<<<c", "octave out of range"));
}

static void test_repeats(void)
{
    CHECK(parse("[cd]3") == 0 && ons(0) == 6);
    CHECK(parse("[c[de]2]3") == 0 && ons(0) == 15);
    CHECK(parse("[[[[c]2]2]2]2") == 0 && ons(0) == 16);
    CHECK(bad("[[[[[c]2]2]2]2]2", "nested deeper"));
    CHECK(bad("[cd", "unclosed ["));
    CHECK(bad("cd]", "unmatched ]"));
    CHECK(bad("[cd]", "count"));
    CHECK(bad("[cd]1", "count"));
    CHECK(bad("[[[[]99]99]99]99 c", "too long"));
    char big[4096];
    big[0] = 0;
    for (int i = 0; i < 45; i++)
        strcat(big, "[c]99 ");
    CHECK(bad(big, "tune too long"));
}

static void test_ties(void)
{
    CHECK(parse("c4&c4") == 0 && T.v[0].n == 2);
    CHECK(T.v[0].ev[1].at_us == 875000 && T.end_us == 1000000);
    CHECK(parse("c4&c8 | c8") == 0 && T.v[0].n == 4);
    CHECK(bad("c&d", "same pitch"));
    CHECK(bad("c&", "needs a note"));
    CHECK(bad("&c", "needs a note before"));
}

static void test_state(void)
{
    CHECK(parse("v50 w2 E1,2,30,4 c v100 w3 d") == 0);
    const mml_event *a = &T.v[0].ev[0], *b = &T.v[0].ev[2];
    CHECK(a->level == 50 && a->wave == 2 && a->has_env);
    CHECK(a->env.attack_ms == 1 && a->env.decay_ms == 2 && a->env.sustain == 30 && a->env.release_ms == 4);
    CHECK(b->level == 100 && b->wave == 3 && b->has_env);
    CHECK(bad("v101 c", "bad level"));
    CHECK(bad("w4 c", "bad wave"));
    CHECK(bad("E1,2,101,4 c", "out of range"));
    CHECK(bad("E1,2 c", "E needs"));
}

static void test_tempo(void)
{
    CHECK(parse("t255 c") == 0 && T.end_us == 60000000LL / 255);
    CHECK(bad("t31 c", "bad tempo"));
    CHECK(bad("t256 c", "bad tempo"));
    CHECK(bad("c t100", "only at the start of voice 1"));
    CHECK(bad("c; t100 c", "only at the start of voice 1"));
}

static void test_voices(void)
{
    CHECK(parse("c; e; g; >c") == 0 && T.nvoices == 4);
    CHECK(parse("c; e;") == 0 && T.nvoices == 2);
    CHECK(parse("c d; r1") == 0 && T.v[1].n == 0 && T.end_us == 2000000);
    CHECK(bad("c;c;c;c;c", "voice 5 col 1: too many voices"));
    CHECK(bad("c; x", "voice 2 col 2: unknown command 'x'"));
    CHECK(bad("c; c c c3", "voice 2 col 7: bad length 3"));
    CHECK(bad("", "no notes"));
    CHECK(bad("r1", "no notes"));
}

static void test_docs(void)       // the tunes in doc/game
{
    CHECK(parse("t140 v70 o5 [e8 g8 a4 g4]2 e8 d8 c2 r2;"
                "w2 v90 o3 [c4 g4 c4 g4]4") == 0);
    CHECK(parse("t132 v60 o5 [c8 e8 g8 e8 f8 a8 g4]2 [d8 f8 a8 f8 g8 b8 >c4]2;"
                "w2 v90 o3 [c4 g4 c4 g4 f4 c4 g4 g4]2") == 0);
}

static void test_misc(void)
{
    CHECK(parse("c | d | e |") == 0 && ons(0) == 3);
    CHECK(parse("C D") == 0 && ons(0) == 2);
    CHECK(bad("c4.....", "too many dots"));
    CHECK(bad("c128", "bad length 128"));
    CHECK(bad("l0 c", "bad length 0"));
    CHECK(bad("c5", "bad length 5"));
    CHECK(mml_parse("c", &T, NULL, 0) == 0);
    mml_free(&T);
}

int main(void)
{
    test_basic();
    test_lengths();
    test_octaves();
    test_repeats();
    test_ties();
    test_state();
    test_tempo();
    test_voices();
    test_docs();
    test_misc();
    mml_free(&T);
    if (failures) {
        printf("test_mml: %d of %d checks failed\n", failures, checks);
        return 1;
    }
    printf("test_mml: all %d checks passed\n", checks);
    return 0;
}
