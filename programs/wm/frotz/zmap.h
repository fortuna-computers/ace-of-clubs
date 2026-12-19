// zmap: the pure parts of the Frotz OS layer (14.28d), host-tested: UI keys to Z-machine key
// codes, Z colors to card palette entries, the input line with its history, and the default
// names of save files. No ui and no Frotz headers: the codes below equal Frotz's ZC_* values
// (zos_input.c checks that at compile time).
#ifndef ZMAP_H
#define ZMAP_H

#include <stddef.h>
#include <stdint.h>

// ---- Keys --------------------------------------------------------------------------------------

#define ZM_BACKSPACE 0x08
#define ZM_RETURN 0x0d
#define ZM_ESCAPE 0x1b
#define ZM_ARROW_UP 0x81
#define ZM_ARROW_DOWN 0x82
#define ZM_ARROW_LEFT 0x83
#define ZM_ARROW_RIGHT 0x84
#define ZM_FKEY_F1 0x85     // F1-F12 are 0x85-0x90
#define ZM_NUMPAD_0 0x91    // 0-9 are 0x91-0x9a
// Keys only the input line uses (outside the Z-machine's codes).
#define ZM_HOME 0x1000
#define ZM_END 0x1001
#define ZM_DELETE 0x1002

// The key as the Z-machine sees it (a ZM_* code, or the character: printable ASCII, Latin-1 and
// other code points up to 0xffff), from the USB HID code, the UI_MOD_* mask and the Unicode
// character (0: none) of a key press. 0: not a key the game gets (Ctrl or Alt held, Shift alone,
// Tab, Page Up/Down...).
int zm_key(int hid, unsigned mods, uint32_t ch);

// ---- Colors ------------------------------------------------------------------------------------

#define ZM_DEFAULT_COLOR 255    // what zs_pen calls ZS_DEFAULT

// The card palette entry (0-15) for a Z-machine color 2-9 (black ... white); ZM_DEFAULT_COLOR for
// 1 (default), for the greys 10-12 (the card has none) and for anything else.
int zm_color(int zcolor);
// The Z-machine color 2-9 nearest to a true color (15 bits: red in bits 0-4, green 5-9, blue
// 10-14), and the true color of a Z color (default and unknown: black on white's side, see .c).
int zm_from_true(unsigned rgb15);
unsigned zm_to_true(int zcolor);

// ---- The input line ----------------------------------------------------------------------------

#define ZL_MAX 255          // characters in a line
#define ZL_HISTORY 20       // lines remembered

typedef struct {
    uint16_t text[ZL_MAX + 1];
    int len, caret;
    int max;                // the game's limit, <= ZL_MAX
    int fixed;              // characters at the start already on the screen: not editable
    uint16_t hist[ZL_HISTORY][ZL_MAX + 1];
    int hlen[ZL_HISTORY];
    int nhist;
    int browse;             // index into hist while walking it; nhist: not walking
} zline;

// Starts a line holding init[0..n) (n may be 0), the caret at its end; the first `fixed`
// characters cannot be edited. The history is kept. max below 1 or above ZL_MAX is clamped.
void zl_begin(zline *l, const uint16_t *init, int n, int max, int fixed);
// An editing key (a ZM_* code, ZM_HOME/END/DELETE or a character). 1 when the line took it
// (changed or not), 0 when it is not an editing key. Up and Down walk the history.
int zl_key(zline *l, int key);
// Remembers the line (past the fixed part) when it is not empty and not the last one remembered;
// the oldest entry goes at ZL_HISTORY.
void zl_remember(zline *l);
// The characters after the fixed part as UTF-8 into out[size] (NUL-ended, cut at a character);
// *caret (may be NULL) is the caret's byte offset in out. Returns the length in bytes.
int zl_utf8(const zline *l, char *out, size_t size, int *caret);

// ---- Save file names ---------------------------------------------------------------------------

// "<home>/zsaves/<story base name><ext>" into out (home NULL or empty: /sd). story is a path or a
// bare name; its last extension is dropped. ext includes the dot. 0, or -1 when out is too small.
int zm_save_path(char *out, size_t size, const char *home, const char *story, const char *ext);

#endif
