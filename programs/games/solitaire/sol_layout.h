// Solitaire's table (task 9.4e5b): where each pile and card is on the 320x240
// screen, and which card a point hits. Pure functions on pile sizes, so they
// are host-tested; solitaire.c draws and maps input.
#ifndef SOL_LAYOUT_H
#define SOL_LAYOUT_H

#include <stdbool.h>

#define SL_CARD_W 35
#define SL_CARD_H 50
#define SL_COL_STEP 45          // 7 columns x 45 = 315
#define SL_X0 3
#define SL_TOP_Y 14             // stock, waste, foundations
#define SL_TAB_Y 70             // tableau
#define SL_DOWN_STEP 4          // visible strip of a face-down card
#define SL_UP_STEP 12           // visible strip of a face-up card (at most)
#define SL_MIN_UP_STEP 6        // a squeezed column keeps at least this
#define SL_FAN_STEP 10          // draw 3: the waste's last cards fan to the right
#define SL_BOTTOM 240           // first row below the table

typedef struct { int x, y, w, h; } sl_rect;

// Same order as klondike.h's kl_pile_kind; SL_NONE: nothing hit.
enum sl_kind { SL_STOCK, SL_WASTE, SL_FOUND, SL_TABLEAU, SL_NONE };

// What the layout needs to know about the piles.
typedef struct {
    int stock, waste, draw;     // card counts; draw 1 or 3
    int found[4];
    int down[7], up[7];         // tableau: face-down and face-up counts
} sl_state;

typedef struct { enum sl_kind kind; int index; int card; } sl_hit;
// card: index in the pile (0 = bottom); -1 for the empty slot of a pile.

sl_rect sl_stock_rect(void);
sl_rect sl_waste_rect(const sl_state *s, int i);     // card i of the waste
sl_rect sl_found_rect(int f);                        // foundation slot f
int sl_up_step(int down, int up);                    // face-up step of a column, squeezed to fit
sl_rect sl_tab_rect(const sl_state *s, int col, int i); // card i of a column (the empty slot when it has none)
// The card under (x, y), front-most first; kind SL_NONE if none. An empty
// pile answers with card -1 (the stock always answers: a click redeals).
sl_hit sl_hit_test(const sl_state *s, int x, int y);
// Where a dragged card with its top-left corner at (x, y) would drop: the
// foundation or tableau pile (not the source) whose top card, or empty slot,
// the card overlaps most. SL_NONE when it overlaps none.
sl_hit sl_drop_target(const sl_state *s, int x, int y, enum sl_kind from_kind, int from_index);

#endif
