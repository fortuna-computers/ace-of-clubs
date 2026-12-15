// Klondike solitaire rules (task 9.4e5a): pure logic, no game library; the game
// (solitaire.c) draws and maps input. Rules and decisions: modules/apps/games.md.
#ifndef KLONDIKE_H
#define KLONDIKE_H

#include <stdbool.h>
#include <stdint.h>

typedef uint8_t kl_card;           // rank 1-13 in bits 0-3, suit in bits 4-5
                                   // (0 clubs, 1 diamonds, 2 hearts, 3 spades), bit 7 face up
#define KL_RANK(c) ((c) & 0x0f)
#define KL_SUIT(c) (((c) >> 4) & 3)
#define KL_RED(c)  (KL_SUIT(c) == 1 || KL_SUIT(c) == 2)
#define KL_UP(c)   (((c) & 0x80) != 0)

enum kl_pile_kind { KL_STOCK, KL_WASTE, KL_FOUND, KL_TABLEAU };
typedef struct { enum kl_pile_kind kind; int index; } kl_pile;   // index: FOUND 0-3, TABLEAU 0-6

typedef struct klondike klondike;  // opaque

klondike *kl_new(uint32_t seed, int draw);        // draw 1 or 3; NULL on ENOMEM or EINVAL
void kl_free(klondike *k);
void kl_deal(klondike *k, uint32_t seed);         // new game, same draw count; clears undo
int  kl_count(const klondike *k, kl_pile p);      // cards in a pile
kl_card kl_card_at(const klondike *k, kl_pile p, int i); // 0 = bottom
// Moves n cards from the top of from to to; true if legal (and done).
bool kl_move(klondike *k, kl_pile from, int n, kl_pile to);
bool kl_can_move(const klondike *k, kl_pile from, int n, kl_pile to);
bool kl_draw(klondike *k);          // stock to waste (draw cards), or redeal waste to stock when the stock is empty; false if both empty
bool kl_to_foundation(klondike *k, kl_pile from); // the double-click: the top card to whichever foundation takes it
bool kl_undo(klondike *k);          // false if nothing to undo
bool kl_can_autocomplete(const klondike *k); // stock and waste empty, every tableau card face up
bool kl_autostep(klondike *k);      // one card to a foundation (lowest rank first); false when none
bool kl_won(const klondike *k);
int  kl_moves(const klondike *k);   // moves made (undo counts back)

#endif
