# Plan 9.25a: the kernel's event ring keeps Exposes

## Goal
Fix TASKS 9.25: after a fast title-bar drag, a large block of the desktop sometimes
keeps the plain desktop colour without the pattern, until another window moves over it.

Likely cause (not yet confirmed by a log): the card never loses an Expose (its queue
drops the oldest *non*-Expose first; `~/prj/fortuna-graphics-card/doc/modules/gui.md`,
"An Expose is never lost"), but the kernel copies the card's events into its own 4 KB
ring (`kernel/gfx/gfx_events.h:11`) that drops the **oldest events whatever they are**
when full (`gfx_events_put`, `kernel/gfx/gfx_events.c:35`). A drag moves the window
60 times a second (card `drag_step`), each move sending Exposes for the root and the
windows beneath, while the WM is blocked writing tile images (`paint_pattern`,
`programs/wm/wm/wm_windows.c:171`) and clients redraw. A lost root Expose = a block the
card filled with the desktop colour (`fc_set_background`, `wm_windows.c:233`) that the
WM never patterns. Such a loss is logged on the UART: `event ring full: dropped the N
oldest events` (`report_losses`, `kernel/gfx/gfx.c:112`).

## Decisions
Entry: `modules/kernel/drivers.md`, DECISIONS "Event ring keeps Exposes (9.25)". What the
code needs beyond it:
- `GFX_EVENTS_SIZE` 4096 -> 8192 (the card's `FORTUNA_EVENT_QUEUE_BYTES` default).
- A constant in `gfx_events.h`: `#define GFX_EVENT_EXPOSE 5` (the event's first byte,
  its type; the card's Expose). `gfx.c` checks it:
  `_Static_assert(GFX_EVENT_EXPOSE == FC_EV_EXPOSE, ...)` (`sdk/fortuna_client/fortuna_client.h:447`).
- A second counter in `gfx_events_t`: `uint32_t dropped_exposes` (Exposes dropped, ever;
  also counted in `dropped`).
- `gfx.c`'s `static gfx_events_t ring` becomes a pointer allocated once in the init
  (`kernel/gfx/gfx.c:323`, before `gfx_events_init`) with
  `heap_caps_malloc(sizeof *ring, MALLOC_CAP_SPIRAM)`; abort with a log if it fails, as
  the init's other failures do (`gfx.c:~320`). `gfx_events.[ch]` stay allocation-free.

## Steps
1. `gfx_events_put`: when the new event doesn't fit, make room by dropping, in order:
   1. the oldest waiting event that is not an Expose (search from the head; removing
      one in the middle moves the newer bytes back over it, keeping the order; the ring
      is small and this only happens when it is full);
   2. if every waiting event is an Expose and the new one is **not** an Expose: drop the
      new event itself (counted in `dropped`, return value counts it);
   3. if every waiting event is an Expose and the new one **is**: drop the oldest
      (counted in `dropped` and `dropped_exposes`).
   Update the header comment of `gfx_events_put` to say this.
2. `GFX_EVENTS_SIZE` 8192, `GFX_EVENT_EXPOSE`, `dropped_exposes` (init sets it to 0).
3. `gfx.c`: the ring in PSRAM (above), `ring.` -> `ring->`, the static assert;
   `report_losses` logs Exposes lost apart, as a warning that names the effect:
   `event ring full: dropped %lu Exposes (%lu in all): the screen may miss a repaint`.
4. `kernel/gfx.h`'s comment on the ring (line ~10): it keeps Exposes when it can (one
   sentence), and regenerate `doc/internals/modules/kernel-gfx.md` from it the way that
   page is made (it is generated from the header's comments).

## Tests (host, `kernel/gfx/test/test_gfx_events.c`, `make test`)
Events in the tests are filled with their tag byte, so tag 5 is an Expose.
- Ring full of mixed events, new Expose: the oldest non-Expose goes, even when Exposes
  are older; every Expose still taken, in order; `dropped` 1, `dropped_exposes` 0.
- Several non-Exposes needed to make room for one big event: dropped oldest first,
  Exposes between them kept, order of the rest kept.
- Removal in the middle across the wrap point (the ring's end): bytes intact
  (fill with sizes that don't divide `GFX_EVENTS_SIZE`, as the existing wrap test does).
- Ring all Exposes, new key event: the key is dropped, the ring unchanged, return 1.
- Ring all Exposes, new Expose: the oldest Expose dropped, `dropped_exposes` 1.
- The existing tests still pass (update the sizes they derive from `GFX_EVENTS_SIZE`
  if any hard-code 4096).
- Board: `make` builds; the battery's GUI files (`test/board/`, grep for `gfx` / `wm`)
  still pass. No new board test: a drag needs the mouse.

## Hand check (Andre, add to COVERAGE "Checks by hand")
Drag the Calculator around very fast for a while, with the UART console open. Expected:
no plain block left on the desktop, and no `event ring full` warning. If a block still
appears **without** the warning, the loss is elsewhere: TASKS 9.25b (not planned) logs
root Exposes and paints with `wm -v` to find whether the WM or the card loses it. If the
warning shows non-Expose drops only, that is harmless (mouse motion).

## Docs
- `doc/internals/modules/kernel-gfx.md` (generated from `kernel/gfx.h`), step 4.
- No user-visible behavior changes otherwise.

## Open
- Not confirmed that the ring overflow is the cause (no UART log of an occurrence);
  the hand check settles it.
