# Plan: Klondike rules engine (9.4e5a)

First of two Solitaire tasks; 9.4e5b ([`games-solitaire-ui.md`](games-solitaire-ui.md)) builds the game on it. Needs 9.4e1 only for the folder (`programs/games/`) and `make test` wiring pattern; no game library code here.

## Goal

A pure C Klondike engine, `programs/games/solitaire/klondike.[ch]`, host-tested: deal, legal moves, draw 1 or 3, redeals, undo, auto-complete, win.

## Decisions

Settled: `modules/apps/games.md`, "Games (9.4e)" (draw 1 default, `-3` for draw 3, unlimited redeals, unlimited undo, auto-complete). The interface below is the module boundary to 9.4e5b, exact:

```c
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
```

- **Rules:** standard Klondike.
  - Tableau: builds down in alternating colors; only a King (or a stack led by one) goes to an empty column; any run of face-up cards that follow the rule moves.
  - Foundations: build up by suit from the Ace. A foundation's top card may go back to the tableau.
  - Turning cards: a face-down card left on top of a tableau column turns up automatically, as part of the same move (undo turns it back down).
  - Draw: with draw 3, only the waste's top card is playable.
- **Shuffle:** Fisher-Yates over the 52 cards with xorshift32(seed); the deal is the usual 1..7 columns with the top card up and the remaining 24 cards in the stock.
- **Undo:** a stack of records (from, to, n, whether a card was turned up, or a draw/redeal), grown with realloc; unlimited.
- **Memory:** no allocation except `kl_new` and the undo stack. Usage errors (bad pile index, n out of range) return false and are logged to stderr with `klondike:`.

## Steps

1. `programs/games/solitaire/klondike.[ch]`. rom.cmake links every `.c` of a program folder into a program (`kernel/main/rom.cmake:86-95`), and the folder has no `main` until e5b. So add `games/solitaire` to `rom_skip` (the subdir-aware check from e1), with a comment "until 9.4e5b"; e5b removes it.
2. Host tests `programs/games/solitaire/test/test_klondike.c` in `make test`.
3. `modules/apps/games.md` Code map: `klondike.[ch]`, its test.
4. `make test`; TASKS.md e5a done; delete this plan.

## Tests

- Host:
  - Deal: the same seed gives the same deal; 52 distinct cards; column i holds i+1 cards with only the top up; 24 in the stock.
  - Draw 1: moves one card. Draw 3: moves three, or fewer at the end; redeal when the stock is empty; both empty gives false.
  - Tableau moves: legal (red 6 on black 7); illegal (same color, wrong rank); a non-King to an empty column is refused; a King stack to an empty column works.
  - Runs and turning: moving a 3-card run turns up the card under it.
  - Foundations: an Ace to an empty foundation; a 2 of another suit is refused. A foundation card back to the tableau works.
  - Double-click: `kl_to_foundation` picks the right foundation.
  - Undo: of a move that turned a card restores it face down; of a draw and of a redeal; 100 random legal moves undone return the exact deal.
  - Auto-complete: `kl_can_autocomplete` false with a face-down card; `kl_autostep` until won.
  - Win: `kl_won` after 52 foundation cards; `kl_moves` counts.
- Board: none (no program yet).

## Open

- Scoring (Windows-style points) is left out: Solitaire records the fastest win only.
