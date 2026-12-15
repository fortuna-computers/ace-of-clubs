// The window manager's names: window ids and the card's image and font
// slots. Plain C, host-tested (test/test_wm_parts.c).
#pragma once

#include <stdbool.h>
#include <stdint.h>

// Window ids are handed out without immediate reuse (the card's advice:
// events for an old window may still be on their way): a counter over
// 1-WM_ID_MAX that wraps and skips ids in use. Ids above WM_ID_MAX are
// the WM's menu item ids (wm_desks.h), never windows.
#define WM_ID_MAX 0xFEFF

typedef struct {
    uint16_t last;
} wm_ids;

typedef bool (*wm_id_used_fn)(void *ctx, uint16_t id);

// The next free id after the last one given; 0 when all are in use.
uint16_t wm_ids_next(wm_ids *ids, wm_id_used_fn used, void *ctx);

// A range of card slots, each free (0) or owned (a client's number, 1-255).
// The lowest free slot is handed out.
typedef struct {
    uint8_t *owner;   // count entries
    int first;        // the range's first slot number
    int count;
} wm_slots;

// Whether the card has room for a double-buffered w x h client area (0x9B):
// two blocks of ((w + 1) / 2) x h bytes, each within the largest free block,
// both within the available memory (card protocol.md, "Memory").
bool wm_double_fits(uint32_t avail, uint32_t largest, unsigned w, unsigned h);

// A free slot for owner: its number, or -ENOSPC.
int wm_slot_alloc(wm_slots *s, uint8_t owner);

// Who owns slot: 0 free, or -1 when it's outside the range.
int wm_slot_owner(const wm_slots *s, int slot);

// Free owner's slot: 0, -EINVAL (outside the range, or free), -EPERM
// (another owner's).
int wm_slot_free(wm_slots *s, int slot, uint8_t owner);

// How many slots owner has.
int wm_slot_count(const wm_slots *s, uint8_t owner);
