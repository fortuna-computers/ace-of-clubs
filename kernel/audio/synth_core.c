#include "synth_core.h"

#include <errno.h>
#include <math.h>

#define TABLE_SIZE 256   // one sine period; nearest entry, like the beep
#define ENV_ONE    65536

static const synth_adsr_t default_env = { .attack_ms = 5, .decay_ms = 0, .release_ms = 50, .sustain = 100 };
static int16_t sine_table[TABLE_SIZE];

void synth_core_init_table(void)
{
    for (int i = 0; i < TABLE_SIZE; i++)
        sine_table[i] = (int16_t)lrintf(sinf(6.2831853f * (float)i / TABLE_SIZE) * 32767.0f);
}

void synth_core_init(synth_core_t *c)
{
    *c = (synth_core_t){0};
}

static uint32_t frames_of(unsigned ms)
{
    return (uint32_t)((uint64_t)ms * SYNTH_RATE / 1000);
}

// Step that takes `distance` (Q16) to zero in n frames, rounded up so the
// stage never runs long; n == 0 jumps.
static int32_t step_for(int32_t distance, uint32_t n)
{
    if (distance <= 0)
        return 0;
    if (n == 0)
        return distance;
    return (int32_t)(((uint32_t)distance + n - 1) / n);
}

static uint32_t inc_for(uint32_t hz)
{
    return (uint32_t)(((uint64_t)hz << 32) / SYNTH_RATE);
}

static int32_t amp_for(int level)
{
    return (int32_t)(((int64_t)level * SYNTH_AMP / 100) << 8);
}

static void enter_decay(synth_chan_t *ch)
{
    if (ch->env <= ch->sustain) {
        ch->env = ch->sustain;
        ch->stage = SYNTH_SUSTAIN;
        return;
    }
    ch->stage = SYNTH_DECAY;
    ch->step = step_for(ch->env - ch->sustain, ch->decay_n);
}

static void start_release(synth_chan_t *ch)
{
    ch->stage = SYNTH_RELEASE;
    ch->step = ch->env > 0 ? step_for(ch->env, ch->release_n) : 1;
}

// Free channel, else a victim by the allocation rule; NULL = none for this prio.
static synth_chan_t *allocate(synth_core_t *c, int prio)
{
    synth_chan_t *free_ch = NULL, *rel_low = NULL, *held_low = NULL, *high = NULL;
#define OLDER(best, ch) ((best) == NULL || (int32_t)((ch)->start - (best)->start) < 0)
    for (int i = 0; i < SYNTH_CHANNELS; i++) {
        synth_chan_t *ch = &c->ch[i];
        if (ch->stage == SYNTH_FREE) {
            free_ch = ch;
            break;
        }
        if (ch->prio == SYNTH_HIGH) {
            if (OLDER(high, ch)) high = ch;
        } else if (ch->stage == SYNTH_RELEASE) {
            if (OLDER(rel_low, ch)) rel_low = ch;
        } else if (OLDER(held_low, ch)) {
            held_low = ch;
        }
    }
#undef OLDER
    if (free_ch)
        return free_ch;
    if (prio != SYNTH_HIGH)
        return NULL;
    if (rel_low) return rel_low;
    if (held_low) return held_low;
    return high;
}

int synth_core_play(synth_core_t *c, int owner, int prio, int wave, const synth_adsr_t *env,
                    uint32_t hz, int level)
{
    if (env == NULL)
        env = &default_env;
    if (prio < SYNTH_LOW || prio > SYNTH_HIGH || wave < SYNTH_SQUARE || wave > SYNTH_NOISE
        || hz < SYNTH_HZ_MIN || hz > SYNTH_HZ_MAX || level < 0 || level > 100
        || env->attack_ms > SYNTH_TIME_MAX || env->decay_ms > SYNTH_TIME_MAX
        || env->release_ms > SYNTH_TIME_MAX || env->sustain > 100)
        return -EINVAL;
    synth_chan_t *ch = allocate(c, prio);
    if (ch == NULL)
        return -EBUSY;
    int index = (int)(ch - c->ch);
    uint32_t gen = ch->gen >= SYNTH_GEN_MAX ? 1 : ch->gen + 1;
    int32_t fade_from = ch->stage == SYNTH_FREE ? 0 : ch->last_out;
    uint16_t lfsr = ch->lfsr ? ch->lfsr : 0xACE1;

    *ch = (synth_chan_t){0};
    ch->gen = gen;
    ch->lfsr = lfsr;
    ch->wave = (uint8_t)wave;
    ch->prio = (uint8_t)prio;
    ch->owner = owner;
    ch->start = c->counter++;
    ch->inc = inc_for(hz);
    ch->amp = ch->amp_target = amp_for(level);
    ch->sustain = (int32_t)((int64_t)env->sustain * ENV_ONE / 100);
    ch->decay_n = frames_of(env->decay_ms);
    ch->release_n = frames_of(env->release_ms);
    ch->fade_from = fade_from;
    ch->fade_left = fade_from ? SYNTH_FADE : 0;
    ch->noise = (int16_t)((int32_t)lfsr - 32768);
    uint32_t attack_n = frames_of(env->attack_ms);
    ch->env = 0;
    if (attack_n == 0) {
        ch->env = ENV_ONE;
        enter_decay(ch);
    } else {
        ch->stage = SYNTH_ATTACK;
        ch->step = step_for(ENV_ONE, attack_n);
    }
    return (int)(gen << 4) | index;
}

// The channel a handle names, or the negative errno.
static int lookup(synth_core_t *c, int owner, int handle, synth_chan_t **out)
{
    if (handle < SYNTH_CHANNELS)
        return -EINVAL;
    synth_chan_t *ch = &c->ch[handle & (SYNTH_CHANNELS - 1)];
    if (ch->stage == SYNTH_FREE)
        return -ESTALE;
    if (ch->owner != owner)
        return -EPERM;
    if (ch->gen != (uint32_t)handle >> 4)
        return -ESTALE;
    *out = ch;
    return 0;
}

int synth_core_set(synth_core_t *c, int owner, int handle, uint32_t hz, int level)
{
    synth_chan_t *ch;
    int err = lookup(c, owner, handle, &ch);
    if (err)
        return err;
    if (hz < SYNTH_HZ_MIN || hz > SYNTH_HZ_MAX || level < 0 || level > 100)
        return -EINVAL;
    ch->inc = inc_for(hz);
    ch->amp_target = amp_for(level);
    return 0;
}

int synth_core_release(synth_core_t *c, int owner, int handle)
{
    synth_chan_t *ch;
    int err = lookup(c, owner, handle, &ch);
    if (err)
        return err;
    if (ch->stage == SYNTH_RELEASE)
        return -ESTALE;
    start_release(ch);
    return 0;
}

void synth_core_release_owner(synth_core_t *c, int owner)
{
    for (int i = 0; i < SYNTH_CHANNELS; i++) {
        synth_chan_t *ch = &c->ch[i];
        if (ch->stage != SYNTH_FREE && ch->stage != SYNTH_RELEASE && ch->owner == owner)
            start_release(ch);
    }
}

int synth_core_busy(const synth_core_t *c)
{
    int n = 0;
    for (int i = 0; i < SYNTH_CHANNELS; i++)
        if (c->ch[i].stage != SYNTH_FREE)
            n++;
    return n;
}

// The oscillator's sample, -32767..32767; advances the phase.
static int32_t osc(synth_chan_t *ch)
{
    uint32_t p = ch->phase;
    uint32_t next = p + ch->inc;
    int32_t v;
    switch (ch->wave) {
    case SYNTH_SINE:
        v = sine_table[p >> 24];
        break;
    case SYNTH_TRIANGLE: {
        int32_t t = (int32_t)(p >> 16);
        v = (t < 32768 ? t * 2 - 32768 : (65535 - t) * 2 - 32768);
        if (v < -32767) v = -32767;
        break;
    }
    case SYNTH_NOISE:
        if (next < p) {   // the phase wrapped: step the Galois LFSR
            ch->lfsr = (uint16_t)((ch->lfsr >> 1) ^ (-(ch->lfsr & 1u) & 0xB400u));
            int32_t n = (int32_t)ch->lfsr - 32768;
            ch->noise = (int16_t)(n < -32767 ? -32767 : n);
        }
        v = ch->noise;
        break;
    default:
        v = (p >> 31) ? -32767 : 32767;
        break;
    }
    ch->phase = next;
    return v;
}

// Advance the envelope by one frame; false when the note ended.
static bool env_advance(synth_chan_t *ch)
{
    switch (ch->stage) {
    case SYNTH_ATTACK:
        ch->env += ch->step;
        if (ch->env >= ENV_ONE) {
            ch->env = ENV_ONE;
            enter_decay(ch);
        }
        break;
    case SYNTH_DECAY:
        ch->env -= ch->step;
        if (ch->env <= ch->sustain) {
            ch->env = ch->sustain;
            ch->stage = SYNTH_SUSTAIN;
        }
        break;
    case SYNTH_RELEASE:
        ch->env -= ch->step;
        if (ch->env <= 0) {
            ch->env = 0;
            return false;
        }
        break;
    default:
        break;
    }
    return !(ch->stage == SYNTH_SUSTAIN && ch->sustain == 0);
}

bool synth_core_fill(synth_core_t *c, int32_t *acc, size_t nframes)
{
    bool any = false;
    for (int k = 0; k < SYNTH_CHANNELS; k++) {
        synth_chan_t *ch = &c->ch[k];
        if (ch->stage == SYNTH_FREE)
            continue;
        any = true;
        int32_t amp_step = nframes ? (ch->amp_target - ch->amp) / (int32_t)nframes : 0;
        for (size_t i = 0; i < nframes; i++) {
            int32_t gain = (int32_t)(((int64_t)ch->amp * ch->env) >> 16);   // Q8
            int32_t v = (int32_t)(((int64_t)osc(ch) * gain) >> 23);
            ch->last_out = v;
            if (ch->fade_left > 0) {
                v += ch->fade_from * ch->fade_left / SYNTH_FADE;
                ch->fade_left--;
            }
            acc[2 * i] += v;
            acc[2 * i + 1] += v;
            ch->amp += amp_step;
            if (!env_advance(ch)) {
                ch->stage = SYNTH_FREE;
                break;
            }
        }
        ch->amp = ch->amp_target;
    }
    return any;
}
