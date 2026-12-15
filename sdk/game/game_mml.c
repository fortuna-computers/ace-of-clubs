// MML parser (task 9.17h2). Time is counted in ticks of 1/1024 of a whole
// note (a 64th note with 4 dots is still a whole number of ticks) and turned
// into microseconds only when an event is stored. A repeat [ ... ]n parses
// its body n times, so its state (octave, length, ...) carries on like in
// the plain text.
#include "game_mml.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_DEPTH   4
#define MAX_WORK    2000000L    // scanned tokens, so empty nested repeats can't run for ever
#define TICKS_WHOLE 1024
#define MAX_DOTS    4

typedef struct {
    const char *vs;             // the voice's text, for the columns
    int vno;                    // 1-based
    int bpm;                    // the tune's, set by voice 1
    bool started;               // a note or rest was parsed in this voice
    int oct, len, dots, vol, wave;
    bool has_env;
    ace_adsr_t env;
    int64_t tick;               // the voice's cursor
    mml_voice *out;
    long work;
    char *err;
    size_t errlen;
    int errno_;                 // set with the first failure
} pstate;

static const char *fail(pstate *ps, const char *at, const char *fmt, ...)
{
    if (ps->errno_ == 0) {
        int n = snprintf(ps->err, ps->errlen, "mml: voice %d col %d: ", ps->vno, (int)(at - ps->vs) + 1);
        if (n > 0 && (size_t)n < ps->errlen) {
            va_list ap;
            va_start(ap, fmt);
            vsnprintf(ps->err + n, ps->errlen - n, fmt, ap);
            va_end(ap);
        }
        ps->errno_ = EINVAL;
    }
    return NULL;
}

static const char *skip_blank(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' || *p == '|')
        p++;
    return p;
}

// Digits at p: 1 and *val when there are some (capped, so no overflow).
static int number(const char **pp, int *val)
{
    const char *p = *pp;
    if (!isdigit((unsigned char)*p))
        return 0;
    long v = 0;
    while (isdigit((unsigned char)*p)) {
        v = v * 10 + (*p - '0');
        if (v > 1000000)
            v = 1000000;
        p++;
    }
    *val = (int)v;
    *pp = p;
    return 1;
}

static int64_t to_us(const pstate *ps, int64_t ticks)
{
    return ticks * 240000000LL / ((int64_t)ps->bpm * TICKS_WHOLE);
}

static int emit(pstate *ps, const char *at, int64_t ticks, bool on, uint32_t hz)
{
    mml_voice *v = ps->out;
    if (v->n >= MML_MAX_EVENTS) {
        fail(ps, at, "tune too long (over %d events)", MML_MAX_EVENTS);
        return -1;
    }
    if ((v->n & 255) == 0) {
        mml_event *n = realloc(v->ev, (size_t)(v->n + 256) * sizeof *n);
        if (n == NULL) {
            ps->errno_ = ENOMEM;
            snprintf(ps->err, ps->errlen, "mml: out of memory");
            return -1;
        }
        v->ev = n;
    }
    mml_event *e = &v->ev[v->n++];
    memset(e, 0, sizeof *e);
    e->at_us = to_us(ps, ticks);
    e->on = on;
    if (on) {
        e->wave = (uint8_t)ps->wave;
        e->level = (uint8_t)ps->vol;
        e->hz = hz;
        e->has_env = ps->has_env;
        e->env = ps->env;
    }
    return 0;
}

// An optional length number and dots after a note or rest: the ticks, or -1.
static int length(pstate *ps, const char **pp)
{
    const char *p = *pp, *at = p;
    int len = ps->len, dots = 0, given = 0;
    if (number(&p, &len)) {
        given = 1;
        if (len < 1 || len > 64 || (len & (len - 1)) != 0) {
            fail(ps, at, "bad length %d", len);
            return -1;
        }
    }
    int written = 0;
    while (*p == '.') {
        written++;
        p++;
    }
    dots = (given ? 0 : ps->dots) + written;
    if (dots > MAX_DOTS) {
        fail(ps, at, "too many dots");
        return -1;
    }
    int t = TICKS_WHOLE / len, total = t;
    for (int i = 0; i < dots; i++) {
        t /= 2;
        total += t;
    }
    *pp = p;
    return total;
}

static const int SEMI[7] = { 9, 11, 0, 2, 4, 5, 7 };    // a b c d e f g

// A note's letter, accidental and length at p: the MIDI number (A4 = 69)
// and the ticks, or NULL.
static const char *note_spec(pstate *ps, const char *p, int *midi, int *ticks)
{
    const char *start = p;
    int semi = SEMI[tolower((unsigned char)*p) - 'a'];
    p++;
    if (*p == '+' || *p == '#') {
        semi++;
        p++;
    } else if (*p == '-') {
        semi--;
        p++;
    }
    *midi = 12 * (ps->oct + 1) + semi;
    *ticks = length(ps, &p);
    if (*ticks < 0)
        return NULL;
    (void)start;
    return p;
}

static uint32_t midi_hz(int midi)
{
    double hz = 440.0 * pow(2.0, (midi - 69) / 12.0) + 0.5;
    if (hz < ACE_SYNTH_HZ_MIN)
        hz = ACE_SYNTH_HZ_MIN;
    if (hz > ACE_SYNTH_HZ_MAX)
        hz = ACE_SYNTH_HZ_MAX;
    return (uint32_t)hz;
}

static const char *parse_body(pstate *ps, const char *p, int depth);

static const char *do_note(pstate *ps, const char *p)
{
    const char *at = p;
    int midi, ticks;
    p = note_spec(ps, p, &midi, &ticks);
    if (p == NULL)
        return NULL;
    // ties: the same pitch again joins into one longer note
    for (;;) {
        const char *q = skip_blank(p);
        if (*q != '&')
            break;
        q = skip_blank(q + 1);
        int m2, t2;
        if (!(tolower((unsigned char)*q) >= 'a' && tolower((unsigned char)*q) <= 'g'))
            return fail(ps, q, "a tie needs a note after it");
        const char *r = note_spec(ps, q, &m2, &t2);
        if (r == NULL)
            return NULL;
        if (m2 != midi)
            return fail(ps, q, "a tie joins two notes of the same pitch");
        ticks += t2;
        p = r;
    }
    int64_t on_us = to_us(ps, ps->tick), end_us = to_us(ps, ps->tick + ticks);
    if (emit(ps, at, ps->tick, true, midi_hz(midi)) < 0)
        return NULL;
    // the note sounds for 7/8 of its length, so repeated notes are heard apart
    ps->out->ev[ps->out->n - 1].at_us = on_us;
    if (emit(ps, at, ps->tick, false, 0) < 0)
        return NULL;
    ps->out->ev[ps->out->n - 1].at_us = on_us + (end_us - on_us) * 7 / 8;
    ps->tick += ticks;
    ps->started = true;
    return p;
}

static const char *do_env(pstate *ps, const char *p)
{
    const char *at = p;
    int v[4];
    const char *q = p + 1;
    for (int i = 0; i < 4; i++) {
        q = skip_blank(q);
        if (!number(&q, &v[i]))
            return fail(ps, q, "E needs attack,decay,sustain,release");
        if (i < 3) {
            q = skip_blank(q);
            if (*q != ',')
                return fail(ps, q, "E needs attack,decay,sustain,release");
            q++;
        }
    }
    if (v[0] > 65535 || v[1] > 65535 || v[3] > 65535 || v[2] > 100)
        return fail(ps, at, "E out of range (times 0-65535 ms, sustain 0-100)");
    ps->env.attack_ms = (uint16_t)v[0];
    ps->env.decay_ms = (uint16_t)v[1];
    ps->env.sustain = (uint8_t)v[2];
    ps->env.release_ms = (uint16_t)v[3];
    ps->has_env = true;
    return q;
}

// Parses until a ']' or the end of the voice; returns where it stopped.
static const char *parse_body(pstate *ps, const char *p, int depth)
{
    for (;;) {
        if (++ps->work > MAX_WORK)
            return fail(ps, p, "tune too long");
        p = skip_blank(p);
        if (*p == '\0' || *p == ']')
            return p;
        char c = *p == 'E' ? 'E' : (char)tolower((unsigned char)*p);   // E is the envelope, e the note
        const char *at = p;
        int n;
        if (c >= 'a' && c <= 'g') {
            p = do_note(ps, p);
        } else if (c == 'r') {
            p++;
            int t = length(ps, &p);
            if (t < 0)
                return NULL;
            ps->tick += t;
            ps->started = true;
        } else if (c == 'o') {
            p++;
            if (!number(&p, &n))
                return fail(ps, p, "o needs an octave");
            if (n > 8)
                return fail(ps, at, "bad octave %d (0-8)", n);
            ps->oct = n;
        } else if (c == '<' || c == '>') {
            int o = ps->oct + (c == '>' ? 1 : -1);
            if (o < 0 || o > 8)
                return fail(ps, at, "octave out of range (0-8)");
            ps->oct = o;
            p++;
        } else if (c == 'l') {
            p++;
            const char *q = p;
            if (!number(&q, &n))
                return fail(ps, p, "l needs a length");
            if (n < 1 || n > 64 || (n & (n - 1)) != 0)
                return fail(ps, p, "bad length %d", n);
            int dots = 0;
            while (*q == '.') {
                dots++;
                q++;
            }
            if (dots > MAX_DOTS)
                return fail(ps, p, "too many dots");
            ps->len = n;
            ps->dots = dots;
            p = q;
        } else if (c == 't') {
            p++;
            if (!number(&p, &n))
                return fail(ps, p, "t needs a tempo");
            if (ps->vno != 1 || ps->started)
                return fail(ps, at, "t only at the start of voice 1");
            if (n < 32 || n > 255)
                return fail(ps, at, "bad tempo %d (32-255)", n);
            ps->bpm = n;
        } else if (c == 'v') {
            p++;
            if (!number(&p, &n))
                return fail(ps, p, "v needs a level");
            if (n > 100)
                return fail(ps, at, "bad level %d (0-100)", n);
            ps->vol = n;
        } else if (c == 'w') {
            p++;
            if (!number(&p, &n))
                return fail(ps, p, "w needs a wave");
            if (n > 3)
                return fail(ps, at, "bad wave %d (0-3)", n);
            ps->wave = n;
        } else if (c == 'E') {
            p = do_env(ps, p);
        } else if (c == '[') {
            if (depth >= MAX_DEPTH)
                return fail(ps, at, "repeats nested deeper than %d", MAX_DEPTH);
            const char *body = p + 1;
            const char *q = parse_body(ps, body, depth + 1);
            if (q == NULL)
                return NULL;
            if (*q != ']')
                return fail(ps, at, "unclosed [");
            q++;
            if (!number(&q, &n) || n < 2 || n > 99)
                return fail(ps, q, "a repeat needs a count of 2-99 after ]");
            for (int i = 1; i < n; i++)
                if (parse_body(ps, body, depth + 1) == NULL)
                    return NULL;
            p = q;
        } else if (c == '&') {
            return fail(ps, at, "a tie needs a note before it");
        } else {
            return fail(ps, at, "unknown command '%c'", *p);
        }
        if (p == NULL)
            return NULL;
        if (ps->errno_)
            return NULL;
    }
}

static int parse_voice(pstate *ps, const char *text)
{
    ps->vs = text;
    const char *end = parse_body(ps, text, 0);
    if (end == NULL)
        return -1;
    if (*end == ']') {
        fail(ps, end, "unmatched ]");
        return -1;
    }
    return 0;
}

void mml_free(mml_tune *t)
{
    for (int i = 0; i < MML_VOICES; i++) {
        free(t->v[i].ev);
        t->v[i].ev = NULL;
        t->v[i].n = 0;
    }
    t->nvoices = 0;
}

static bool blank(const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (!strchr(" \t\r\n|", s[i]))
            return false;
    return true;
}

int mml_parse(const char *text, mml_tune *out, char *err, size_t errlen)
{
    memset(out, 0, sizeof *out);
    if (err && errlen)
        err[0] = '\0';
    char dummy[2];
    if (err == NULL || errlen == 0) {
        err = dummy;
        errlen = sizeof dummy;
    }
    pstate ps = { .bpm = 120, .err = err, .errlen = errlen };
    int64_t end = 0;
    int notes = 0;
    const char *seg = text;
    for (int vno = 1;; vno++) {
        const char *semi = strchr(seg, ';');
        size_t n = semi ? (size_t)(semi - seg) : strlen(seg);
        if (!(semi == NULL && blank(seg, n) && vno > 1)) {      // a blank last voice is dropped
            if (vno > MML_VOICES) {
                ps.vno = vno;
                ps.vs = seg;
                fail(&ps, seg, "too many voices (%d at most)", MML_VOICES);
                goto bad;
            }
            char *copy = malloc(n + 1);       // strndup is not in the ABI
            if (copy != NULL) {
                memcpy(copy, seg, n);
                copy[n] = '\0';
            }
            if (copy == NULL) {
                ps.errno_ = ENOMEM;
                snprintf(err, errlen, "mml: out of memory");
                goto bad;
            }
            ps.vno = vno;
            ps.oct = 4; ps.len = 4; ps.dots = 0; ps.vol = 80; ps.wave = 0;
            ps.has_env = false; ps.started = false; ps.tick = 0;
            ps.out = &out->v[vno - 1];
            int r = parse_voice(&ps, copy);
            free(copy);
            if (r < 0)
                goto bad;
            out->nvoices = vno;
            notes += ps.out->n;
            int64_t e = to_us(&ps, ps.tick);
            if (e > end)
                end = e;
        }
        if (semi == NULL)
            break;
        seg = semi + 1;
    }
    if (notes == 0) {
        ps.vno = 1;
        ps.vs = text;
        fail(&ps, text, "the tune has no notes");
        goto bad;
    }
    out->end_us = end;
    return 0;
bad:
    mml_free(out);
    errno = ps.errno_ ? ps.errno_ : EINVAL;
    return -1;
}
