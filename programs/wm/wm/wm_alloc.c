// Window ids and card slots (wm_alloc.h).
#include "wm_alloc.h"

#include <errno.h>

uint16_t wm_ids_next(wm_ids *ids, wm_id_used_fn used, void *ctx)
{
    uint16_t id = ids->last;
    for (int tries = 0; tries < WM_ID_MAX; tries++) {
        id = id >= WM_ID_MAX ? 1 : (uint16_t)(id + 1);
        if (!used(ctx, id)) {
            ids->last = id;
            return id;
        }
    }
    return 0;
}

int wm_slot_alloc(wm_slots *s, uint8_t owner)
{
    for (int i = 0; i < s->count; i++) {
        if (s->owner[i] == 0) {
            s->owner[i] = owner;
            return s->first + i;
        }
    }
    return -ENOSPC;
}

int wm_slot_owner(const wm_slots *s, int slot)
{
    if (slot < s->first || slot >= s->first + s->count)
        return -1;
    return s->owner[slot - s->first];
}

int wm_slot_free(wm_slots *s, int slot, uint8_t owner)
{
    int who = wm_slot_owner(s, slot);
    if (who <= 0)
        return -EINVAL;
    if (who != owner)
        return -EPERM;
    s->owner[slot - s->first] = 0;
    return 0;
}

int wm_slot_count(const wm_slots *s, uint8_t owner)
{
    int n = 0;
    for (int i = 0; i < s->count; i++)
        n += s->owner[i] == owner;
    return n;
}

bool wm_double_fits(uint32_t avail, uint32_t largest, unsigned w, unsigned h)
{
    uint64_t half = (uint64_t)((w + 1) / 2) * h;
    return half <= largest && 2 * half <= avail;
}
