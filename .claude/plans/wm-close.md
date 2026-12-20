# Plan: force close and orphaned programs (18.5.1, 18.5.3)

Two tasks, each its own commit. Delete this file with the second.

## 18.5.1 A second click on the close box kills the program

Decision: `modules/apps/gui.md` "Force close on a second click (18.5.1)".

Facts:
- `programs/wm/wm/wm_windows.c:881-891`: `win_close_asked(w)`: a blocked window (it has a
  dialog) activates the dialog; otherwise `WM_CLOSE_REQUESTED` goes to `w->owner`. Called from
  the close box (`:899-900`) and the bar's close button.
- `client_t` has `pid` (`programs/wm/wm/wm.h:86-89`); windows hang off `win_t.owner`.

Steps:
1. `win_t` gets `uint32_t close_asked_ms` (0: not asked). `win_close_asked` stamps it
   (monotonic ms) when it sends the request.
2. The client gets `uint32_t last_window_ms`, stamped when it creates a window (dialogs and
   popups included).
3. In `win_close_asked`, before sending: if `close_asked_ms != 0`, now - close_asked_ms >=
   1000, and the owner's `last_window_ms` < `close_asked_ms`: log
   `force close: <name> (pid N)` and `kill(pid, SIGKILL)`; the normal disconnect path cleans
   up the windows (no special cleanup here). A blocked window still activates its dialog
   (unchanged: the dialog came after the first click anyway).
4. A pure helper for the rule (`wm_states.c` or a new tiny function) so it is host-testable:
   `bool win_force_close(uint32_t now, uint32_t asked, uint32_t last_window)`.
5. Host test: asked 0 -> no; 999 ms -> no; 1000 ms -> yes; a window opened after the request
   -> no.
6. Board: `wmtest` can register a client that ignores `WM_CLOSE_REQUESTED`; a test in
   `wm.t` sends two close-box clicks 1.2 s apart (if the battery can click the frame: check how
   `wm.t` clicks today; if it can't, hand check only).
7. Docs: `doc/user/` WM page (windows: "click close again after a second to force a program
   that does not answer to close"). Hand check (COVERAGE): a hung program (`wmtest hang` or
   a `while true` Lua GUI script) closes on the second click; notepad with unsaved text shows
   its dialog and a second click does not kill it.

## 18.5.3 A program keeps running after its window is gone

Report (Andre): a program "can die but keep running after its window is hidden"; it can then
only be killed from Settings > Processes. Andre (2026-12-20): it was a network app that froze,
then its window vanished: the hung-client path below is the expected cause.

Steps:
1. Reproduce with a network app that freezes (18.11.1 wiki, 18.14.1 weather, 18.16.5 mail). Watch `ps` (18.6.1, or kshell `ps`)
   and the WM log when the window goes.
2. Candidates to check, with the code to read:
   - The WM disconnects a client it judges hung (`WM_HUNG_MS 2000`, `wm.h:38-39`;
     `doc/internals/wm-protocol.md:125-128`): its windows go, but the process is not killed and
     keeps running (a busy loop or a blocked network call). Likely match.
   - The program's UI thread died (a crash in a thread other than main?) while main waits.
   - The window was destroyed by the program, which then blocks on exit (a thread join on a
     stuck network job).
3. Fix (agreed with Andre for the hung-client path): the WM, after disconnecting a hung client,
   sends it SIGTERM, and SIGKILL 2 s later if it is still there (log both). Ask Andre before
   changing course if the cause turns out to be different.
4. Test: a `wmtest` mode that stops reading its queue; after the WM drops it, the process
   ends within 3 s (board test in `wm.t`).
5. Docs: `doc/internals/wm-protocol.md` "Rules to keep in mind" (a hung client is now ended),
   if that is the fix.
