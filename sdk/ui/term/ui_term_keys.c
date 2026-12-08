// Keys to libvterm, which turns them into xterm's byte sequences (and knows
// application cursor keys and the other modes). Adapted from
// fortuna-graphics-card src/terminal/keys.c (same author and license).
#include "ui_term_internal.h"

typedef struct {
    VTermKey key;   // what the key sends
    bool numpad;    // a keypad digit or period: with Num Lock off (no digit from
    VTermKey nav;   // the layout) it sends nav instead, or nothing
} KeyMap;

// Indexed by USB HID key code; keys not listed send the layout's character.
static const KeyMap special[256] = {
    [0x28] = { .key = VTERM_KEY_ENTER },
    [0x29] = { .key = VTERM_KEY_ESCAPE },
    [0x2A] = { .key = VTERM_KEY_BACKSPACE },
    [0x2B] = { .key = VTERM_KEY_TAB },
    [0x3A] = { .key = VTERM_KEY_FUNCTION(1) },
    [0x3B] = { .key = VTERM_KEY_FUNCTION(2) },
    [0x3C] = { .key = VTERM_KEY_FUNCTION(3) },
    [0x3D] = { .key = VTERM_KEY_FUNCTION(4) },
    [0x3E] = { .key = VTERM_KEY_FUNCTION(5) },
    [0x3F] = { .key = VTERM_KEY_FUNCTION(6) },
    [0x40] = { .key = VTERM_KEY_FUNCTION(7) },
    [0x41] = { .key = VTERM_KEY_FUNCTION(8) },
    [0x42] = { .key = VTERM_KEY_FUNCTION(9) },
    [0x43] = { .key = VTERM_KEY_FUNCTION(10) },
    [0x44] = { .key = VTERM_KEY_FUNCTION(11) },
    [0x45] = { .key = VTERM_KEY_FUNCTION(12) },
    [0x49] = { .key = VTERM_KEY_INS },
    [0x4A] = { .key = VTERM_KEY_HOME },
    [0x4B] = { .key = VTERM_KEY_PAGEUP },
    [0x4C] = { .key = VTERM_KEY_DEL },
    [0x4D] = { .key = VTERM_KEY_END },
    [0x4E] = { .key = VTERM_KEY_PAGEDOWN },
    [0x4F] = { .key = VTERM_KEY_RIGHT },
    [0x50] = { .key = VTERM_KEY_LEFT },
    [0x51] = { .key = VTERM_KEY_DOWN },
    [0x52] = { .key = VTERM_KEY_UP },
    [0x54] = { .key = VTERM_KEY_KP_DIVIDE },
    [0x55] = { .key = VTERM_KEY_KP_MULT },
    [0x56] = { .key = VTERM_KEY_KP_MINUS },
    [0x57] = { .key = VTERM_KEY_KP_PLUS },
    [0x58] = { .key = VTERM_KEY_ENTER },   // CR, as xterm's numeric keypad (libvterm's KP_ENTER sends LF)
    [0x59] = { .key = VTERM_KEY_KP_1, .numpad = true, .nav = VTERM_KEY_END },
    [0x5A] = { .key = VTERM_KEY_KP_2, .numpad = true, .nav = VTERM_KEY_DOWN },
    [0x5B] = { .key = VTERM_KEY_KP_3, .numpad = true, .nav = VTERM_KEY_PAGEDOWN },
    [0x5C] = { .key = VTERM_KEY_KP_4, .numpad = true, .nav = VTERM_KEY_LEFT },
    [0x5D] = { .key = VTERM_KEY_KP_5, .numpad = true, .nav = VTERM_KEY_NONE },
    [0x5E] = { .key = VTERM_KEY_KP_6, .numpad = true, .nav = VTERM_KEY_RIGHT },
    [0x5F] = { .key = VTERM_KEY_KP_7, .numpad = true, .nav = VTERM_KEY_HOME },
    [0x60] = { .key = VTERM_KEY_KP_8, .numpad = true, .nav = VTERM_KEY_UP },
    [0x61] = { .key = VTERM_KEY_KP_9, .numpad = true, .nav = VTERM_KEY_PAGEUP },
    [0x62] = { .key = VTERM_KEY_KP_0, .numpad = true, .nav = VTERM_KEY_INS },
    [0x63] = { .key = VTERM_KEY_KP_PERIOD, .numpad = true, .nav = VTERM_KEY_DEL },
    [0x67] = { .key = VTERM_KEY_KP_EQUAL },
    [0x68] = { .key = VTERM_KEY_FUNCTION(13) },
    [0x69] = { .key = VTERM_KEY_FUNCTION(14) },
    [0x6A] = { .key = VTERM_KEY_FUNCTION(15) },
    [0x6B] = { .key = VTERM_KEY_FUNCTION(16) },
    [0x6C] = { .key = VTERM_KEY_FUNCTION(17) },
    [0x6D] = { .key = VTERM_KEY_FUNCTION(18) },
    [0x6E] = { .key = VTERM_KEY_FUNCTION(19) },
    [0x6F] = { .key = VTERM_KEY_FUNCTION(20) },
    [0x70] = { .key = VTERM_KEY_FUNCTION(21) },
    [0x71] = { .key = VTERM_KEY_FUNCTION(22) },
    [0x72] = { .key = VTERM_KEY_FUNCTION(23) },
    [0x73] = { .key = VTERM_KEY_FUNCTION(24) },
};

VTermModifier ui_term__vmods(unsigned mods)
{
    unsigned m = VTERM_MOD_NONE;
    if (mods & UI_MOD_SHIFT)
        m |= VTERM_MOD_SHIFT;
    if (mods & UI_MOD_CTRL)
        m |= VTERM_MOD_CTRL;
    if (mods & UI_MOD_ALT)
        m |= VTERM_MOD_ALT;
    return (VTermModifier)m;   // Super has no xterm encoding: dropped
}

// The characters libvterm's keypad keys send in numeric keypad mode.
static bool libvterm_keypad_char(uint32_t ch)
{
    return (ch >= '0' && ch <= '9') || ch == '.';
}

void ui_term__key(VTerm *vt, const ui_key *k)
{
    VTermModifier mod = ui_term__vmods(k->mods);
    VTermKey key = VTERM_KEY_NONE;
    const KeyMap *map = (k->hid >= 0 && k->hid < 256) ? &special[k->hid] : NULL;
    if (map != NULL) {
        key = map->key;
        if (map->numpad && k->ch == 0)
            key = map->nav;   // Num Lock off (or Shift): the layout gives no character
        else if (map->numpad && !libvterm_keypad_char(k->ch))
            key = VTERM_KEY_NONE;   // e.g. a decimal comma: the layout's character
    }
    if (key != VTERM_KEY_NONE)
        vterm_keyboard_key(vt, key, mod);
    else if (k->ch != 0)
        vterm_keyboard_unichar(vt, k->ch, mod);
}
