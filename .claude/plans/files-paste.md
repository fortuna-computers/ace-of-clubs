# Plan: 9.9d File manager: Cut/Copy/Paste, progress dialog, drag-and-drop

## Goal
Finish the file manager: the internal clipboard and Paste, the modal progress
dialog for every job (Paste, drop, Delete), name-clash prompts, and
drag-and-drop from the list onto tree nodes and folder rows. One layer (the
program), one tested commit. Effort M.

Needs 9.9c (the program), 9.9a1 and 9.9a2 (drag in the library). Check:
`ls programs/files/files.c; grep -n "ui_tree_set_drop_node" sdk/ui/ui.h`; if
missing, stop and say so.

## Decisions
See `modules/apps/files.md`, Decisions, "File manager (9.9)", and
`modules/apps/ui.md` "Drag and drop (9.9a)". What the code needs beyond them:

- **Files:** `files_clip.c/.h` (the clipboard: `char **paths`, `int n`, `bool
  cut`; set, clear, take), `files_job.c/.h` (runs one `fj_job`: the timer,
  the progress dialog, clash and error boxes, the refresh at the end). One job
  at a time; menus and drops are refused while one runs.
- **Progress dialog:** `ui_dialog_new(owner=main window)` built when the job
  has run 500 ms and isn't done (`ui_timer` one-shot): a label "Copying name"
  / "Moving name" / "Deleting name", a progress bar (range 0-1000 =
  done*1000/total, busy mode until the scan phase ends), Cancel -> `fj_cancel`.
  Closed when the job ends. Asynchronous dialog (not `ui_dialog_run`): the step
  timer keeps running in the main loop.
- **Clash:** on `FJ_ASK` stop the step timer, `ui_message_box` Yes/No/Cancel
  "name already exists in folder. Replace it?" (asynchronous; its
  `UI_DIALOG_DONE` calls `fj_answer` and restarts the timer).
- **Paste:** dest = the list's folder (or the selected tree node's folder when
  the tree has focus). Kind: copy -> `FJ_COPY`; cut -> `fp_same_volume ?
  FJ_MOVE_RENAME : FJ_MOVE_COPY` (per job: by the first source; sources of a
  clipboard come from one folder so share a volume). Cut clipboard cleared when
  the job ends (even partly failed: the moved items are gone from the source).
  Paste greyed: empty clipboard, read-only dest, or a job running.
- **Drag:** the list's `UI_DRAG_BEGIN`: accept when no job runs (the selected
  rows are the payload, taken at BEGIN). `UI_DRAG_OVER` on the tree: node =
  `ui_tree_node_at`; on the list: row = `ui_list_row_at`, only a folder row
  that isn't selected (dragged) counts, else NONE. Effect by the Win95 rule
  (Ctrl -> COPY, Shift -> MOVE, else same volume ? MOVE : COPY); NONE for a
  read-only target, the source's own folder, or a dragged folder itself or
  under it (`fp_inside`). Set/clear the drop outline on each OVER (clear the
  other pane's), and on `UI_DRAG_END`. `UI_DROP`: start the job as Paste would.
- **Refresh after a job:** the list, and the tree nodes of the source and
  destination folders (collapse-and-re-expand keeps it simple: remove their
  children and let `UI_EXPAND` refill if they were open).

## Steps
1. `files_clip.c`, `files_job.c`; move 9.9c's Delete stepping into
   `files_job.c` so Delete gets the dialog too.
2. Enable Cut/Copy/Paste in the menus and context menus.
3. Drag handlers on the list and the tree.
4. `doc/user/apps/gui/files.md`: Cut/Copy/Paste, drag (the Win95 rule, Ctrl
   and Shift), the progress dialog, name clashes.
5. Code map in `.claude/modules/apps/files.md`; `.claude/COVERAGE.md` by-hand
   checks.

## Tests
Host: the clipboard (set/take/clear, cut flag) in `test_files.c` if
`files_clip.c` has no UI calls (keep it so).
By hand (Andre, board):
- Copy a file in `/sd` and Paste in another folder; Paste again (still there);
  Paste into the same folder -> "Copy of name".
- Cut a folder, Paste elsewhere on `/sd`: instant (rename), gone from source.
- Copy from `/sys` to `/sd` (cross-volume copy); a ~200 KB file shows the
  progress dialog; Cancel mid-way leaves no partial file.
- Paste onto an existing name: Yes, No, Cancel each.
- Drag a file onto a tree folder (move), with Ctrl (copy), onto `/sys`
  (refused, no outline), onto a folder row in the list, onto itself (refused).
- Drag a folder into its own subfolder (refused).
- Esc during a drag: nothing happens.
- `files.t` still passes.
