// Host tests of the Klondike engine (task 9.4e5a). Includes the .c to build
// arbitrary positions through the struct.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../klondike.c"

#define C(rank, suit) ((kl_card)((rank) | (suit) << 4))   // face down
#define UP(c) ((kl_card)((c) | 0x80))
enum { CLUBS, DIAMONDS, HEARTS, SPADES };

static kl_pile TAB(int i) { return (kl_pile){KL_TABLEAU, i}; }
static kl_pile FND(int i) { return (kl_pile){KL_FOUND, i}; }
static const kl_pile STOCK = {KL_STOCK, 0}, WASTE = {KL_WASTE, 0};

static void clear(klondike *k)
{
    k->stock.n = k->waste.n = 0;
    for (int i = 0; i < NFOUND; i++) k->found[i].n = 0;
    for (int i = 0; i < NTAB; i++) k->tab[i].n = 0;
    k->nundo = 0;
}

static bool same(const klondike *a, const klondike *b)
{
    const pile_t *pa = &a->stock, *pb = &b->stock;
    // stock, waste, found[4], tab[7] are contiguous in the struct
    for (int i = 0; i < 2 + NFOUND + NTAB; i++)
        if (pa[i].n != pb[i].n || memcmp(pa[i].c, pb[i].c, pa[i].n))
            return false;
    return true;
}

static void test_deal(void)
{
    klondike *a = kl_new(42, 1), *b = kl_new(42, 1), *c = kl_new(43, 1);
    assert(a && b && c);
    assert(same(a, b) && !same(a, c));
    bool seen[52] = {0};
    int total = 0;
    for (int i = 0; i < 2 + NFOUND + NTAB; i++) {
        const pile_t *p = &a->stock + i;
        for (int j = 0; j < p->n; j++) {
            int id = KL_SUIT(p->c[j]) * 13 + KL_RANK(p->c[j]) - 1;
            assert(!seen[id]);
            seen[id] = true;
            total++;
        }
    }
    assert(total == 52);
    for (int i = 0; i < 7; i++) {
        assert(kl_count(a, TAB(i)) == i + 1);
        for (int j = 0; j <= i; j++)
            assert(KL_UP(kl_card_at(a, TAB(i), j)) == (j == i));
    }
    assert(kl_count(a, STOCK) == 24 && kl_count(a, WASTE) == 0);
    assert(kl_new(1, 2) == NULL);
    kl_deal(a, 43);
    assert(same(a, c));
    kl_free(a); kl_free(b); kl_free(c);
}

static void test_draw(void)
{
    klondike *k = kl_new(1, 1);
    assert(kl_draw(k) && kl_count(k, STOCK) == 23 && kl_count(k, WASTE) == 1);
    assert(KL_UP(kl_card_at(k, WASTE, 0)));
    kl_free(k);

    k = kl_new(1, 3);
    assert(kl_draw(k) && kl_count(k, WASTE) == 3 && kl_count(k, STOCK) == 21);
    for (int i = 0; i < 7; i++) assert(kl_draw(k));
    assert(kl_count(k, STOCK) == 0 && kl_count(k, WASTE) == 24);
    assert(kl_draw(k));                       // redeal
    assert(kl_count(k, STOCK) == 24 && kl_count(k, WASTE) == 0);
    assert(!KL_UP(kl_card_at(k, STOCK, 0)));
    assert(kl_draw(k) && kl_count(k, WASTE) == 3);
    kl_free(k);

    k = kl_new(1, 3);
    k->stock.n = 2;
    assert(kl_draw(k) && kl_count(k, WASTE) == 2);   // fewer at the end
    clear(k);
    assert(!kl_draw(k));
    kl_free(k);
}

static void test_tableau(void)
{
    klondike *k = kl_new(1, 1);
    clear(k);
    push(&k->tab[0], UP(C(7, SPADES)));
    push(&k->tab[1], UP(C(6, HEARTS)));
    push(&k->tab[2], UP(C(6, CLUBS)));
    push(&k->tab[3], UP(C(5, HEARTS)));
    assert(kl_can_move(k, TAB(1), 1, TAB(0)));        // red 6 on black 7
    assert(!kl_can_move(k, TAB(2), 1, TAB(0)));       // black on black
    assert(!kl_can_move(k, TAB(3), 1, TAB(0)));       // wrong rank
    assert(!kl_can_move(k, TAB(0), 1, TAB(0)));
    assert(!kl_can_move(k, TAB(0), 1, TAB(4)));       // non-King to empty column
    assert(!kl_move(k, TAB(2), 1, TAB(0)) && k->nundo == 0);
    assert(kl_move(k, TAB(1), 1, TAB(0)) && kl_count(k, TAB(0)) == 2);
    assert(!kl_can_move(k, TAB(4), 1, TAB(0)));      // empty source: logged usage error
    clear(k);
    push(&k->tab[0], UP(C(13, SPADES)));
    push(&k->tab[0], UP(C(12, HEARTS)));
    push(&k->tab[0], UP(C(11, CLUBS)));
    assert(kl_move(k, TAB(0), 3, TAB(5)) && kl_count(k, TAB(5)) == 3);
    assert(!kl_can_move(k, TAB(5), 4, TAB(0)));      // n out of range
    kl_free(k);
}

static void test_run_turns(void)
{
    klondike *k = kl_new(1, 1);
    clear(k);
    push(&k->tab[0], C(9, CLUBS));
    push(&k->tab[0], UP(C(8, HEARTS)));
    push(&k->tab[0], UP(C(7, SPADES)));
    push(&k->tab[0], UP(C(6, DIAMONDS)));
    push(&k->tab[1], UP(C(9, SPADES)));
    assert(!kl_can_move(k, TAB(0), 2, TAB(1)));       // 7,6: 7 on 9 is the wrong rank
    assert(kl_move(k, TAB(0), 3, TAB(1)));            // the run 8,7,6 on black 9
    assert(kl_count(k, TAB(1)) == 4);
    assert(KL_UP(kl_card_at(k, TAB(0), 0)));           // turned up
    assert(kl_undo(k));
    assert(!KL_UP(kl_card_at(k, TAB(0), 0)) && kl_count(k, TAB(0)) == 4);
    kl_free(k);
}

static void test_foundation(void)
{
    klondike *k = kl_new(1, 1);
    clear(k);
    push(&k->tab[0], UP(C(1, HEARTS)));
    push(&k->tab[1], UP(C(2, CLUBS)));
    push(&k->tab[2], UP(C(2, HEARTS)));
    assert(!kl_can_move(k, TAB(1), 1, FND(0)));       // 2 on empty
    assert(kl_move(k, TAB(0), 1, FND(2)));
    assert(!kl_can_move(k, TAB(1), 1, FND(2)));       // wrong suit
    assert(kl_to_foundation(k, TAB(2)));              // lands on the hearts pile
    assert(kl_count(k, FND(2)) == 2);
    assert(kl_move(k, FND(2), 1, TAB(3)) == false);   // 2 of hearts on empty: not a King
    push(&k->tab[4], UP(C(3, SPADES)));
    assert(kl_move(k, FND(2), 1, TAB(4)));            // red 2 on black 3
    assert(kl_count(k, FND(2)) == 1);
    assert(!kl_to_foundation(k, TAB(1)));             // club 2, no ace
    push(&k->tab[5], UP(C(1, CLUBS)));
    assert(kl_to_foundation(k, TAB(5)) && kl_count(k, FND(0)) == 1);   // first empty
    assert(kl_to_foundation(k, TAB(1)) && kl_count(k, FND(0)) == 2);
    kl_free(k);
}

static void test_undo(void)
{
    klondike *k = kl_new(7, 3), *orig = kl_new(7, 3);
    assert(!kl_undo(k));
    kl_draw(k);
    assert(kl_moves(k) == 1 && kl_undo(k) && same(k, orig) && kl_moves(k) == 0);
    while (kl_count(k, STOCK)) kl_draw(k);
    assert(kl_draw(k));                               // redeal
    assert(kl_undo(k) && kl_count(k, WASTE) == 24);
    while (kl_undo(k)) ;
    assert(same(k, orig));
    // 100 random legal moves, then all undone
    uint32_t s = 12345;
    int made = 0;
    for (int tries = 0; made < 100 && tries < 100000; tries++) {
        int r = (int)(xorshift32(&s) % 40);
        if (r < 8) { if (kl_draw(k)) made++; continue; }
        kl_pile from = r < 12 ? WASTE : TAB(r % 7), to = r % 3 ? TAB((int)(xorshift32(&s) % 7)) : FND((int)(xorshift32(&s) % 4));
        int n = from.kind == KL_TABLEAU ? 1 + (int)(xorshift32(&s) % 4) : 1;
        if (n <= kl_count(k, from) && kl_move(k, from, n, to)) made++;
    }
    assert(made == 100 && kl_moves(k) == 100);
    while (kl_undo(k)) ;
    assert(same(k, orig));
    kl_free(k); kl_free(orig);
}

static void test_autocomplete_and_win(void)
{
    klondike *k = kl_new(1, 1);
    assert(!kl_can_autocomplete(k));                  // stock not empty
    clear(k);
    push(&k->tab[0], C(2, CLUBS));
    assert(!kl_can_autocomplete(k));                  // face-down card
    clear(k);
    // all 52 cards face up in the tableau, each column one suit, high to low
    for (int s = 0; s < 4; s++)
        for (int r = 13; r >= 1; r--)
            push(&k->tab[s], UP(C(r, s)));
    assert(kl_can_autocomplete(k) && !kl_won(k));
    int steps = 0;
    while (kl_autostep(k)) {
        steps++;
        assert(!kl_won(k) || steps == 52);
    }
    assert(steps == 52 && kl_won(k) && kl_moves(k) == 52);
    assert(!kl_autostep(k));
    kl_free(k);
}

int main(void)
{
    test_deal();
    test_draw();
    test_tableau();
    test_run_turns();
    test_foundation();
    test_undo();
    test_autocomplete_and_win();
    puts("test_klondike: ok");
    return 0;
}
