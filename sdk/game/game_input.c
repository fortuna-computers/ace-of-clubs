// Input (task 9.17a): the WM's and card's events as game events, and the
// set of keys held now. The card sends no key repeat outside terminal mode,
// so each key comes as one DOWN and one UP.
#include "game_internal.h"

#include <stdio.h>
#include <string.h>

static uint8_t held[256 / 8];

void gin_reset(void)
{
    memset(held, 0, sizeof held);
}

bool gin_key_down(uint8_t key)
{
    return held[key / 8] & (1u << (key % 8));
}

static void set_held(uint8_t key, bool down)
{
    if (down)
        held[key / 8] |= (uint8_t)(1u << (key % 8));
    else
        held[key / 8] &= (uint8_t)~(1u << (key % 8));
}

// One code point as UTF-8 into out (5 bytes); "" for 0 or one out of range.
static void utf8(uint32_t c, char *out)
{
    if (c == 0 || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF)) {
        out[0] = '\0';
    } else if (c < 0x80) {
        out[0] = (char)c;
        out[1] = '\0';
    } else if (c < 0x800) {
        out[0] = (char)(0xC0 | c >> 6);
        out[1] = (char)(0x80 | (c & 0x3F));
        out[2] = '\0';
    } else if (c < 0x10000) {
        out[0] = (char)(0xE0 | c >> 12);
        out[1] = (char)(0x80 | (c >> 6 & 0x3F));
        out[2] = (char)(0x80 | (c & 0x3F));
        out[3] = '\0';
    } else {
        out[0] = (char)(0xF0 | c >> 18);
        out[1] = (char)(0x80 | (c >> 12 & 0x3F));
        out[2] = (char)(0x80 | (c >> 6 & 0x3F));
        out[3] = (char)(0x80 | (c & 0x3F));
        out[4] = '\0';
    }
}

static void card_event(const FcEvent *c, gin_emit emit, void *ctx)
{
    game_event ev = { .mods = c->modifiers };
    switch (c->type) {
    case FC_EV_KEYBOARD:
        ev.type = c->pressed ? GAME_EV_KEY_DOWN : GAME_EV_KEY_UP;
        ev.key = c->key.hid;
        utf8(c->key.ch, ev.ch);
        set_held(ev.key, c->pressed);
        break;
    case FC_EV_MOUSE_BUTTON:
        ev.x = c->mouse_button.x;
        ev.y = c->mouse_button.y;
        if (c->mouse_button.button == FC_BUTTON_WHEEL_UP
            || c->mouse_button.button == FC_BUTTON_WHEEL_DOWN) {
            if (!c->pressed)
                return;   // one press per notch; its release says nothing
            ev.type = GAME_EV_WHEEL;
            ev.button = c->mouse_button.button == FC_BUTTON_WHEEL_UP ? 1 : -1;
        } else {
            ev.type = c->pressed ? GAME_EV_MOUSE_DOWN : GAME_EV_MOUSE_UP;
            ev.button = c->mouse_button.button;
        }
        break;
    case FC_EV_MOUSE_MOTION:
        ev.type = GAME_EV_MOUSE_MOVE;
        ev.x = c->mouse_motion.x;
        ev.y = c->mouse_motion.y;
        break;
    case FC_EV_EXPOSE:
        ev.type = GAME_EV_EXPOSE;
        ev.x = c->expose.x;
        ev.y = c->expose.y;
        ev.w = c->expose.w;
        ev.h = c->expose.h;
        break;
    default:
        return;
    }
    emit(&ev, ctx);
}

void gin_release_all(gin_emit emit, void *ctx)
{
    for (int k = 0; k < 256; k++) {
        if (gin_key_down((uint8_t)k)) {
            set_held((uint8_t)k, false);
            game_event up = { .type = GAME_EV_KEY_UP, .key = (uint8_t)k };
            emit(&up, ctx);
        }
    }
}

void gin_translate(const wm_event *in, gin_emit emit, void *ctx)
{
    game_event ev = { 0 };
    switch (in->type) {
    case WM_EV_CARD:
        card_event(&in->card, emit, ctx);
        return;
    case WM_EV_FOCUS:
        // The UPs would go to the window that got the focus: release every
        // held key here, so none stays down forever.
        if (!in->focus_in)
            gin_release_all(emit, ctx);
        ev.type = GAME_EV_FOCUS;
        ev.focus = in->focus_in;
        break;
    case WM_EV_CLOSE_REQUESTED:
        ev.type = GAME_EV_QUIT;
        break;
    case WM_EV_ERROR:
        fprintf(stderr, "game: the WM refused message 0x%02x (id %u): errno %d\n",
                in->error.msg_type, in->error.id, in->error.err);
        return;
    default:
        return;   // geometry, state, theme...: nothing a game needs
    }
    emit(&ev, ctx);
}

bool gin_is_escape(const wm_event *ev)
{
    return ev->type == WM_EV_CARD && ev->card.type == FC_EV_KEYBOARD && ev->card.pressed
           && ev->card.key.hid == 0x2A   // Backspace
           && (ev->card.modifiers & (GAME_MOD_CTRL | GAME_MOD_ALT)) == (GAME_MOD_CTRL | GAME_MOD_ALT);
}

bool gin_is_toggle(const wm_event *ev)
{
    return ev->type == WM_EV_CARD && ev->card.type == FC_EV_KEYBOARD && ev->card.pressed
           && ev->card.key.hid == 0x28   // Enter
           && ev->card.modifiers == GAME_MOD_CTRL;
}

bool gin_is_enter_up(const wm_event *ev)
{
    return ev->type == WM_EV_CARD && ev->card.type == FC_EV_KEYBOARD && !ev->card.pressed
           && ev->card.key.hid == 0x28;
}
