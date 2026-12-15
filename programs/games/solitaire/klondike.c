// Klondike rules engine (task 9.4e5a). See klondike.h.
#include "klondike.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NCARDS 52
#define NFOUND 4
#define NTAB   7

typedef struct { kl_card c[NCARDS]; int n; } pile_t;   // c[0] is the bottom

enum rec_kind { REC_MOVE, REC_DRAW, REC_REDEAL };

typedef struct {
    uint8_t kind;      // enum rec_kind
    uint8_t n;         // cards moved (draw: cards drawn)
    uint8_t turned;    // a face-down card was turned up under the moved cards
    kl_pile from, to;  // REC_MOVE only
} record_t;

struct klondike {
    int draw;
    pile_t stock, waste, found[NFOUND], tab[NTAB];
    record_t *undo;
    int nundo, capundo;
};

static pile_t *pile_of(const klondike *k, kl_pile p)
{
    klondike *m = (klondike *)k;
    switch (p.kind) {
    case KL_STOCK:  return p.index == 0 ? &m->stock : NULL;
    case KL_WASTE:  return p.index == 0 ? &m->waste : NULL;
    case KL_FOUND:  return p.index >= 0 && p.index < NFOUND ? &m->found[p.index] : NULL;
    case KL_TABLEAU: return p.index >= 0 && p.index < NTAB ? &m->tab[p.index] : NULL;
    }
    return NULL;
}

static kl_pile mk(enum kl_pile_kind kind, int index)
{
    return (kl_pile){kind, index};
}

static void push(pile_t *p, kl_card c) { p->c[p->n++] = c; }

static uint32_t xorshift32(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *s = x;
}

static bool add_record(klondike *k, record_t r)
{
    if (k->nundo == k->capundo) {
        int cap = k->capundo ? k->capundo * 2 : 64;
        record_t *u = realloc(k->undo, cap * sizeof *u);
        if (!u) {
            fprintf(stderr, "klondike: no memory for the undo stack (%d records)\n", cap);
            return false;     // the move is still made; it just cannot be undone
        }
        k->undo = u;
        k->capundo = cap;
    }
    k->undo[k->nundo++] = r;
    return true;
}

klondike *kl_new(uint32_t seed, int draw)
{
    if (draw != 1 && draw != 3) {
        fprintf(stderr, "klondike: draw must be 1 or 3, not %d\n", draw);
        return NULL;
    }
    klondike *k = calloc(1, sizeof *k);
    if (!k) {
        fprintf(stderr, "klondike: out of memory\n");
        return NULL;
    }
    k->draw = draw;
    kl_deal(k, seed);
    return k;
}

void kl_free(klondike *k)
{
    if (!k)
        return;
    free(k->undo);
    free(k);
}

void kl_deal(klondike *k, uint32_t seed)
{
    kl_card deck[NCARDS];
    for (int i = 0; i < NCARDS; i++)
        deck[i] = (kl_card)((i % 13 + 1) | (i / 13) << 4);
    uint32_t s = seed ? seed : 0x9e3779b9;     // xorshift cannot start from 0
    for (int i = NCARDS - 1; i > 0; i--) {
        int j = (int)(xorshift32(&s) % (uint32_t)(i + 1));
        kl_card t = deck[i]; deck[i] = deck[j]; deck[j] = t;
    }
    k->stock.n = k->waste.n = 0;
    for (int i = 0; i < NFOUND; i++)
        k->found[i].n = 0;
    int d = 0;
    for (int i = 0; i < NTAB; i++) {
        k->tab[i].n = 0;
        for (int j = 0; j <= i; j++)
            push(&k->tab[i], deck[d++] | (j == i ? 0x80 : 0));
    }
    while (d < NCARDS)
        push(&k->stock, deck[d++]);
    k->nundo = 0;
}

int kl_count(const klondike *k, kl_pile p)
{
    const pile_t *pl = pile_of(k, p);
    if (!pl) {
        fprintf(stderr, "klondike: kl_count: bad pile %d/%d\n", p.kind, p.index);
        return 0;
    }
    return pl->n;
}

kl_card kl_card_at(const klondike *k, kl_pile p, int i)
{
    const pile_t *pl = pile_of(k, p);
    if (!pl || i < 0 || i >= pl->n) {
        fprintf(stderr, "klondike: kl_card_at: bad pile %d/%d or index %d\n", p.kind, p.index, i);
        return 0;
    }
    return pl->c[i];
}

// Can card c go on top of foundation f?
static bool found_accepts(const pile_t *f, kl_card c)
{
    if (f->n == 0)
        return KL_RANK(c) == 1;
    kl_card top = f->c[f->n - 1];
    return KL_SUIT(top) == KL_SUIT(c) && KL_RANK(c) == KL_RANK(top) + 1;
}

// Can card c (the lowest of a run) go on tableau column t?
static bool tab_accepts(const pile_t *t, kl_card c)
{
    if (t->n == 0)
        return KL_RANK(c) == 13;
    kl_card top = t->c[t->n - 1];
    return KL_UP(top) && KL_RANK(top) == KL_RANK(c) + 1 && KL_RED(top) != KL_RED(c);
}

// Validates the arguments; logs and returns false on a usage error.
static bool check_args(const klondike *k, kl_pile from, int n, kl_pile to,
                       const pile_t **pf, const pile_t **pt)
{
    *pf = pile_of(k, from);
    *pt = pile_of(k, to);
    if (!*pf || !*pt || n < 1 || n > (*pf)->n) {
        fprintf(stderr, "klondike: bad move: %d/%d x%d -> %d/%d\n",
                from.kind, from.index, n, to.kind, to.index);
        return false;
    }
    return true;
}

bool kl_can_move(const klondike *k, kl_pile from, int n, kl_pile to)
{
    const pile_t *f, *t;
    if (!check_args(k, from, n, to, &f, &t))
        return false;
    if (f == t || from.kind == KL_STOCK || to.kind == KL_STOCK || to.kind == KL_WASTE)
        return false;
    if (from.kind != KL_TABLEAU && n != 1)
        return false;
    // The moved cards must be a face-up run, descending in alternating colors.
    for (int i = f->n - n; i < f->n; i++) {
        if (!KL_UP(f->c[i]))
            return false;
        if (i > f->n - n) {
            kl_card a = f->c[i - 1], b = f->c[i];
            if (KL_RANK(a) != KL_RANK(b) + 1 || KL_RED(a) == KL_RED(b))
                return false;
        }
    }
    kl_card lead = f->c[f->n - n];
    if (to.kind == KL_FOUND)
        return n == 1 && found_accepts(t, lead);
    return tab_accepts(t, lead);
}

bool kl_move(klondike *k, kl_pile from, int n, kl_pile to)
{
    if (!kl_can_move(k, from, n, to))
        return false;
    pile_t *f = pile_of(k, from), *t = pile_of(k, to);
    for (int i = f->n - n; i < f->n; i++)
        push(t, f->c[i]);
    f->n -= n;
    uint8_t turned = 0;
    if (from.kind == KL_TABLEAU && f->n > 0 && !KL_UP(f->c[f->n - 1])) {
        f->c[f->n - 1] |= 0x80;
        turned = 1;
    }
    add_record(k, (record_t){REC_MOVE, (uint8_t)n, turned, from, to});
    return true;
}

bool kl_draw(klondike *k)
{
    if (k->stock.n > 0) {
        int n = k->stock.n < k->draw ? k->stock.n : k->draw;
        for (int i = 0; i < n; i++)
            push(&k->waste, k->stock.c[--k->stock.n] | 0x80);
        add_record(k, (record_t){REC_DRAW, (uint8_t)n, 0, {0}, {0}});
        return true;
    }
    if (k->waste.n == 0)
        return false;
    int n = k->waste.n;
    while (k->waste.n > 0)
        push(&k->stock, k->waste.c[--k->waste.n] & 0x7f);
    add_record(k, (record_t){REC_REDEAL, (uint8_t)n, 0, {0}, {0}});
    return true;
}

// The foundation that takes c, preferring one already holding its suit; -1 if none.
static int foundation_for(const klondike *k, kl_card c)
{
    int empty = -1;
    for (int i = 0; i < NFOUND; i++) {
        if (k->found[i].n == 0) {
            if (empty < 0)
                empty = i;
        } else if (found_accepts(&k->found[i], c)) {
            return i;
        }
    }
    return KL_RANK(c) == 1 ? empty : -1;
}

bool kl_to_foundation(klondike *k, kl_pile from)
{
    const pile_t *f = pile_of(k, from);
    if (!f || from.kind == KL_STOCK) {
        fprintf(stderr, "klondike: kl_to_foundation: bad pile %d/%d\n", from.kind, from.index);
        return false;
    }
    if (from.kind == KL_FOUND || f->n == 0)
        return false;
    int fi = foundation_for(k, f->c[f->n - 1]);
    return fi >= 0 && kl_move(k, from, 1, mk(KL_FOUND, fi));
}

bool kl_undo(klondike *k)
{
    if (k->nundo == 0)
        return false;
    record_t r = k->undo[--k->nundo];
    switch (r.kind) {
    case REC_DRAW:
        for (int i = 0; i < r.n; i++)
            push(&k->stock, k->waste.c[--k->waste.n] & 0x7f);
        break;
    case REC_REDEAL:
        for (int i = 0; i < r.n; i++)
            push(&k->waste, k->stock.c[--k->stock.n] | 0x80);
        break;
    case REC_MOVE: {
        pile_t *f = pile_of(k, r.from), *t = pile_of(k, r.to);
        if (r.turned)
            f->c[f->n - 1] &= 0x7f;
        for (int i = t->n - r.n; i < t->n; i++)
            push(f, t->c[i]);
        t->n -= r.n;
        break;
    }
    }
    return true;
}

bool kl_can_autocomplete(const klondike *k)
{
    if (k->stock.n || k->waste.n)
        return false;
    for (int i = 0; i < NTAB; i++)
        for (int j = 0; j < k->tab[i].n; j++)
            if (!KL_UP(k->tab[i].c[j]))
                return false;
    return true;
}

bool kl_autostep(klondike *k)
{
    kl_pile best = {KL_STOCK, 0};
    int best_rank = 99;
    for (int i = -1; i < NTAB; i++) {
        kl_pile p = i < 0 ? mk(KL_WASTE, 0) : mk(KL_TABLEAU, i);
        const pile_t *pl = pile_of(k, p);
        if (pl->n == 0)
            continue;
        kl_card c = pl->c[pl->n - 1];
        if (KL_UP(c) && KL_RANK(c) < best_rank && foundation_for(k, c) >= 0) {
            best = p;
            best_rank = KL_RANK(c);
        }
    }
    return best_rank != 99 && kl_to_foundation(k, best);
}

bool kl_won(const klondike *k)
{
    int n = 0;
    for (int i = 0; i < NFOUND; i++)
        n += k->found[i].n;
    return n == NCARDS;
}

int kl_moves(const klondike *k)
{
    return k->nundo;
}
