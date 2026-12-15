// game.audio (task 9.17h5): LÖVE-shaped Sources over the library's Sound calls.
// A Source is a userdata of one of four kinds: a loaded sample (static), a
// synth effect (static, parameters kept, one note per :play), a music file or
// a MML tune (stream, started at :play). Only one music plays at a time, so
// the Source that started it is remembered in `current`.
#include <errno.h>
#include <math.h>
#include <string.h>

#include "game_mml.h"
#include "lgame.h"

#define SOURCE_MT "game.audio.Source"

enum { K_SAMPLE, K_SFX, K_FILE, K_TUNE };

typedef struct {
    int kind;
    int snd;            // K_SAMPLE: the sound handle
    int gen;            // lgame_generation() when snd was loaded
    game_sfx sfx;       // K_SFX: what :play starts (level = the Source's volume)
    int last;           // K_SFX: the last note's handle, -1 for none
    double ends;        // K_SFX: game time (s) when the last note is over; HUGE_VAL if held
    int level;          // 0-100
    bool loop;
    // The path or the MML text is the user value, so it lives as long as the Source.
} source;

static const source *current;      // the Source whose music is playing

static source *check_source(lua_State *L, int i)
{
    return luaL_checkudata(L, i, SOURCE_MT);
}

static source *new_source(lua_State *L, int kind, const char *text)
{
    source *s = lua_newuserdatauv(L, sizeof *s, 1);
    *s = (source){ .kind = kind, .snd = -1, .last = -1, .level = 100 };
    luaL_setmetatable(L, SOURCE_MT);
    if (text) {
        lua_pushstring(L, text);
        lua_setiuservalue(L, -2, 1);
    }
    return s;
}

static const char *source_text(lua_State *L, int i)
{
    lua_getiuservalue(L, i, 1);
    const char *t = lua_tostring(L, -1);
    lua_pop(L, 1);
    return t;
}

static int fail(lua_State *L, const char *what)
{
    lua_pushnil(L);
    lua_pushfstring(L, "%s: %s", what, strerror(errno));
    return 2;
}

// ---- game.audio ----

static int audio_beep(lua_State *L)
{
    if (game_beep() < 0)
        return fail(L, "beep");
    lua_pushboolean(L, 1);
    return 1;
}

static int audio_new_source(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    static const char *const types[] = { "static", "stream", NULL };
    int type = luaL_checkoption(L, 2, NULL, types);
    if (type == 1) {
        new_source(L, K_FILE, path);
        return 1;
    }
    int h = game_sound_load(path);
    if (h < 0)
        return luaL_error(L, "game.audio.newSource: %s: %s", path, strerror(errno));
    source *s = new_source(L, K_SAMPLE, path);
    s->snd = h;
    s->gen = lgame_generation();
    return 1;
}

static int audio_new_tune(lua_State *L)
{
    const char *mml = luaL_checkstring(L, 1);
    mml_tune t;
    char err[96] = "";
    if (mml_parse(mml, &t, err, sizeof err) < 0)
        return luaL_error(L, "game.audio.newTune: %s", err[0] ? err : strerror(errno));
    mml_free(&t);
    new_source(L, K_TUNE, mml);
    return 1;
}

static int wave_option(lua_State *L, int idx, const char *key)
{
    static const char *const names[] = { "square", "sine", "triangle", "noise", NULL };
    lua_getfield(L, idx, key);
    int w = luaL_checkoption(L, -1, "square", names);   // nil: square
    lua_pop(L, 1);
    return w;
}

static double num_field(lua_State *L, int idx, const char *key, double def)
{
    lua_getfield(L, idx, key);
    double v = lua_isnil(L, -1) ? def : luaL_checknumber(L, -1);
    lua_pop(L, 1);
    return v;
}

static uint16_t ms_field(lua_State *L, int idx, const char *key)
{
    double v = num_field(L, idx, key, 0);
    luaL_argcheck(L, v >= 0 && v <= 10, idx, lua_pushfstring(L, "%s must be 0-10 seconds", key));
    return (uint16_t)floor(v * 1000 + 0.5);
}

static int audio_new_sfx(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    source *s = new_source(L, K_SFX, NULL);
    game_sfx *x = &s->sfx;
    x->wave = (uint8_t)wave_option(L, 1, "wave");
    double hz = num_field(L, 1, "freq", 440), to = num_field(L, 1, "to", 0);
    luaL_argcheck(L, hz >= 20 && hz <= 20000, 1, "freq must be 20-20000");
    luaL_argcheck(L, to == 0 || (to >= 20 && to <= 20000), 1, "to must be 20-20000");
    x->hz = (uint16_t)floor(hz + 0.5);
    x->hz_end = (uint16_t)floor(to + 0.5);
    double len = num_field(L, 1, "length", 0.1);
    luaL_argcheck(L, len >= 0 && len <= 60, 1, "length must be 0-60 seconds");
    x->ms = (uint16_t)floor(len * 1000 + 0.5);
    double vol = num_field(L, 1, "volume", 1);
    luaL_argcheck(L, vol >= 0 && vol <= 1, 1, "volume must be 0-1");
    s->level = (int)floor(vol * 100 + 0.5);
    bool env = false;       // any envelope field given
    for (const char *const *k = (const char *const[]){ "attack", "decay", "release", "sustain", NULL }; *k; k++) {
        env |= lua_getfield(L, 1, *k) != LUA_TNIL;
        lua_pop(L, 1);
    }
    if (env) {      // the synth's own defaults for the fields left out
        x->env.attack_ms = lua_getfield(L, 1, "attack") == LUA_TNIL ? 5 : ms_field(L, 1, "attack");
        lua_pop(L, 1);
        x->env.decay_ms = ms_field(L, 1, "decay");
        x->env.release_ms = lua_getfield(L, 1, "release") == LUA_TNIL ? 50 : ms_field(L, 1, "release");
        lua_pop(L, 1);
        double sus = num_field(L, 1, "sustain", 1);
        luaL_argcheck(L, sus >= 0 && sus <= 1, 1, "sustain must be 0-1");
        x->env.sustain = (uint8_t)floor(sus * 100 + 0.5);
    }
    return 1;
}

static int audio_set_music_volume(lua_State *L)
{
    double v = luaL_checknumber(L, 1);
    luaL_argcheck(L, v >= 0 && v <= 1, 1, "volume must be 0-1");
    game_music_level((int)floor(v * 100 + 0.5));
    return 0;
}

static int audio_pause(lua_State *L)
{
    game_audio_pause(lua_toboolean(L, 1));
    return 0;
}

// ---- Source methods ----

static double now_s(void)
{
    return game_ticks() / 1000.0;
}

static int src_play(lua_State *L)
{
    source *s = check_source(L, 1);
    int r = 0;
    switch (s->kind) {
    case K_SAMPLE:
        if (s->gen != lgame_generation())
            return luaL_error(L, "the sound is from an earlier game.run");
        r = game_sound_play(s->snd, s->level);
        break;
    case K_SFX: {
        game_sfx x = s->sfx;
        x.level = (uint8_t)s->level;
        r = game_sfx_play(&x);
        if (r >= 0) {
            s->last = r;
            int rel = s->sfx.env.release_ms ? s->sfx.env.release_ms : 50;
            s->ends = x.ms ? now_s() + (x.ms + rel) / 1000.0 : HUGE_VAL;
            r = 0;
        }
        break;
    }
    case K_FILE:
        r = game_music_file(source_text(L, 1), s->loop);
        break;
    case K_TUNE:
        r = game_music_mml(source_text(L, 1), s->loop);
        break;
    }
    if (r < 0)
        return fail(L, "play");
    if (s->kind == K_FILE || s->kind == K_TUNE) {
        game_music_level(s->level);
        current = s;
    }
    lua_pushboolean(L, 1);
    return 1;
}

static int src_stop(lua_State *L)
{
    source *s = check_source(L, 1);
    if (s->kind == K_SFX && s->last >= 0) {
        game_sfx_stop(s->last);
        s->ends = 0;
    } else if ((s->kind == K_FILE || s->kind == K_TUNE) && current == s) {
        game_music_stop();
        current = NULL;
    }
    return 0;
}

static int src_set_volume(lua_State *L)
{
    source *s = check_source(L, 1);
    double v = luaL_checknumber(L, 2);
    luaL_argcheck(L, v >= 0 && v <= 1, 2, "volume must be 0-1");
    s->level = (int)floor(v * 100 + 0.5);
    if ((s->kind == K_FILE || s->kind == K_TUNE) && current == s)
        game_music_level(s->level);
    return 0;
}

static int src_get_volume(lua_State *L)
{
    lua_pushnumber(L, check_source(L, 1)->level / 100.0);
    return 1;
}

static int src_set_looping(lua_State *L)
{
    source *s = check_source(L, 1);
    if (s->kind != K_FILE && s->kind != K_TUNE)
        return luaL_error(L, "looping needs a stream source");
    s->loop = lua_toboolean(L, 2);
    return 0;
}

static int src_is_looping(lua_State *L)
{
    lua_pushboolean(L, check_source(L, 1)->loop);
    return 1;
}

static int src_is_playing(lua_State *L)
{
    source *s = check_source(L, 1);
    bool on = false;
    if (s->kind == K_FILE || s->kind == K_TUNE)
        on = current == s && game_music_playing();
    else if (s->kind == K_SFX)
        on = s->last >= 0 && now_s() < s->ends;
    lua_pushboolean(L, on);     // a sample: always false (its voices are not tracked)
    return 1;
}

static int src_gc(lua_State *L)
{
    source *s = check_source(L, 1);
    if (s->kind == K_SAMPLE && s->snd >= 0 && s->gen == lgame_generation())
        game_sound_free(s->snd);
    if (current == s) {
        game_music_stop();
        current = NULL;
    }
    return 0;
}

int lgame_open_audio(lua_State *L)
{
    static const luaL_Reg methods[] = {
        { "play", src_play }, { "stop", src_stop },
        { "setVolume", src_set_volume }, { "getVolume", src_get_volume },
        { "setLooping", src_set_looping }, { "isLooping", src_is_looping },
        { "isPlaying", src_is_playing }, { NULL, NULL },
    };
    static const luaL_Reg fns[] = {
        { "beep", audio_beep }, { "newSource", audio_new_source },
        { "newTune", audio_new_tune }, { "newSfx", audio_new_sfx },
        { "setMusicVolume", audio_set_music_volume }, { "pause", audio_pause },
        { NULL, NULL },
    };
    if (luaL_newmetatable(L, SOURCE_MT)) {
        lua_pushcfunction(L, src_gc);
        lua_setfield(L, -2, "__gc");
        luaL_newlib(L, methods);
        lua_setfield(L, -2, "__index");
    }
    lua_pop(L, 1);
    luaL_newlib(L, fns);
    return 1;
}
