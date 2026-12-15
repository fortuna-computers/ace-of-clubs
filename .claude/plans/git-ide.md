# Plan: Git commands in the IDE (14.24e)

Goal: a Git menu and two toolbar buttons in the IDE (`programs/wm/ide/`):
Commit + Push…, Pull, Status. They run `/sys/sh/git` in the output pane
like Play.

Decisions and reasons: `.claude/modules/apps/ide.md`, entry "Git in the IDE
(14.24e)". Needs 14.24d (a working `git` with `pull`, `status --porcelain`,
and `commit` exit codes). Effort S, one commit.

## Background to read

- `doc/user/apps/gui/ide.md` (menus, toolbar, Play, the output pane) and the
  Code map of `.claude/modules/apps/ide.md`.
- `programs/wm/ide/ide_run.c`: Play's runner. `spawn_lua` (~line 304) spawns
  on the pty slave with its own process group and the project folder as
  cwd; `finish` (~line 127) closes the run, prints `[exited N]` and
  restarts on `run.restart`; `ide_run_play` (~line 333).
- `doc/developer/gui/ui.md`, "Message and input boxes" (`ui_input_box_run`
  for the commit message).
- `doc/user/apps/shell/git.md` (14.24d) for `git`'s exit codes.

## Steps

1. **Generalize the runner, without changing Play's behavior.** `spawn_lua`
   becomes `spawn_on_pty(slave, path, argv)`. A run holds a **queue of up to
   3 commands** (argv arrays, owned by the run). `finish` starts the next one
   when the exit code is 0. Otherwise it stops and prints
   `[git failed: <step>, exit N]` (for Play, the `[exited N]` line is
   unchanged). Error scanning (F4) runs only for Play. Keep the pure part
   (the queue: push, next-on-exit, the result line) in a small
   `ide_seq.[ch]` with host tests in `make test`, like `ide_errscan`.
2. **`programs/wm/ide/ide_git.c`** (new; add it to the module's Code map):
   - `ide_git_available()`: `app.root` has a `.git` folder (`stat`).
     It is checked when a project opens and after each git run, to enable or
     grey the Git menu items and to show or hide the two toolbar buttons.
   - **Busy check** shared by the three items: if a program is running,
     ask "Stop the program?" (Yes / Cancel). Yes stops it and starts the git
     run when it has ended, as Play's restart does.
   - **Commit + Push…** (Ctrl+Shift+K, toolbar "⇡ Commit+Push"):
     1. Save all tabs (as Play does). If a save fails, stop with its
        message.
     2. Run `git status --porcelain` with stdout on a **pipe**, not the
        pty, and wait for it. Empty output: a message box "Nothing to
        commit." and stop.
     3. `ui_input_box_run` "Commit message:", with OK disabled while empty
        (if the input box can't do that, refuse an empty message with a
        message box and ask again). Cancel stops.
     4. Queue `git add -A`, `git commit -m <msg>` and `git push`. Show the
        output pane.
   - **Pull** (Ctrl+Shift+L, toolbar "⇣ Pull"): save all; if a tab is
     still modified (save failed), a message box and stop. Queue
     `git pull`. When the run ends (any exit code): refresh the tree
     (`ide_tree` refresh keeps open folders), then for each open tab whose
     file's mtime or size changed since it was loaded, reload it (tabs are
     clean here). Open each file that `git status --porcelain` (again on a
     pipe) reports as conflicted (`UU`, `AA`, `DU`, `UD`) in a tab.
     Needs the tab to remember its file's mtime and size at load and save
     (add to `ide_file` if it isn't there).
   - **Status** (Git menu only): queue `git status`.
3. **Menus and toolbar** (`ide.c`): a Git menu between Run and Help with
   "Commit + Push…", "Pull", separator, "Status". Two toolbar buttons after
   Stop, shown only when `ide_git_available()`. They follow the toolbar
   setting like the others.
4. **Tests:** host tests of `ide_seq` (a queue of 3 with all exits 0 runs
   all; exit 1 at step 2 stops with the right line; Play's single command
   unchanged; queue full refuses). `ide.t` cannot drive menus: add to
   `COVERAGE.md` "Checks by hand": Commit + Push on a project cloned from a
   local bare repo (and once from GitHub with `.git-credentials`, and once
   with no matching line, typing the token in the pane), nothing to commit,
   empty message, Pull with a fast-forward reloading an open tab, Pull with
   a conflict opening the file, a git command while Play runs, a folder
   without `.git` (items grey, buttons hidden).
5. **Docs:** `doc/user/apps/gui/ide.md`: a "Git" section (what each item runs,
   the order and where it stops, the credential prompt in the pane, pull's
   reload). Add the Git menu to its menus table and its keys to the keys
   list. Delete this plan file and update the TASKS.md row.

## Open

- Whether `ui_input_box` can disable OK on empty text. Step 2's fallback
  covers it.
